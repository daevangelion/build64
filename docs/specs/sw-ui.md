# Shadow Warrior: the front end's look (UI section)

Status: revision 1 (SpecSwUi, dirty side, 2026-12-06). What the cook needs
to make a UI section (`docs/formats/n64-ui.md`, "the format" below) for
the three Shadow Warrior carts (D28): the screens the original draws, its
three fonts, its pictures, its texts per edition, its menu sounds and
music, how each slot of the format is filled from Shadow Warrior's data,
and what the format lacks for Shadow Warrior's look. Written from the game
reference, the player's data and the oracle.

Tags as in `docs/PROVENANCE.md` 6. `[data]` claims are printed by
`test/oracle/sw/ui.py survey`. `[oracle <game>/<picture>]` names a picture
fixture of section 9. "The original" is Shadow Warrior's game code as the
oracle runs it; "SW", "TD", "WT" are Shadow Warrior, Twin Dragon and Wanton
Destruction. Paragraphs headed "Proposal" are this project's design, not
statements about the original.

## 0. Conventions

- Positions are in the original's 320 x 200 screen units, x right, y down,
  scaled to the real screen (x by width / 320, y by height / 200). Every
  front-end picture and text of the original is drawn with `rotatesprite`
  stat bits 2 (scale to 320 x 200) and 8 (ignore the view's top clip)
  [static]; "corner" means bit 16 as well (the tile's top-left at the
  point), "centred" means without it: the tile's top-left lies at the point
  minus (w / 2 + x offset, h / 2 + y offset), w and h the tile's size,
  w / 2 rounded down, the offsets from the tile's `picanm` (`build-tiles.md`)
  [static].
- "Centred on the screen" for a text: x = (320 - width) div 2, the width as
  section 2 measures it [static].
- The clock is the 120 Hz `totalclock`; the game's tick is 3 units [static].

## 1. Screens of the original

### 1.1 Order at program start

1. **Logo screen**: tile 2325 (320 x 200, "3D REALMS PRESENTS") at corner
   (0, 0), stat 2 + 8 + 16 + 64, shade 0, pal 0, drawn with the palette of
   the file `3DREALMS.PAL` (in every GRP), not the game's. Up to 5 s (600
   clock units); a key or button ends it early. CD track 2 starts with it
   (`sw-audio.md` 6) [static] [oracle sw/logo].
2. The intro cutscene (`sw-audio.md` 7) [static].
3. **Menu level**: the title picture (1.2) at shade 20 with the main menu
   always open over it (closing the root menu reopens it at once); the
   music of level slot 0 (track 2) keeps playing [static]
   [oracle sw/menu-main-0].

### 1.2 Pictures behind the screens

| Screen | Tile | Placement | Shade, pal |
|---|---|---|---|
| title picture | 2324 (320 x 200) | corner (0, 0), stat 2 + 8 + 16 + 64 | 0, 0 [oracle sw/title] |
| menu level, loading screen, "Loading..." / "Saving..." | 2324 | as above | 20, 0 [static] [oracle sw/loading-1] |
| main menu header | 2366 (317 x 28, offsets (0, -1)) | centred at (160, 15): top-left (2, 2) | 2, 0 [static] [data] |
| menu title bar (every menu with a title text) | 2427 (300 x 23) | corner (10, 2) | 2, 0 [static] [oracle sw/menu-episode-0] |
| end-of-level screen | 5120 (320 x 200) | corner (0, 0), stat 2 + 8 + 16 + 64 | 0, 0 [static] [oracle sw/bonus] |
| end-of-level figure (Lo Wang) | 5121 + frame (97 x 99) | corner (158, 86), same stat | 0, 0 [static] |
| multiplayer totals | 5114 (320 x 200) | corner (0, 0) | 0, 0 [static] |
| credits (after Zilla) | 5111 and 5118 alternating every 8 s | corner (0, 0) | 0, 0 [static] |
| save/load: slot box | 2924 (138 x 130) | corner (5, 26) | 0, 0 [static] |
| save/load: picture frame | 2919 (170 x 110) | corner (146, 26) | 0, 0 [static] |
| save/load: empty picture | 2922 (160 x 100) | corner (151, 31), stat + 64 | 0, 0 [static] |
| save/load: slot cursor | 2918 (134 x 10) | corner (8, 27 + 13 k), k the slot | 0, 0 [static] |
| option toggles | 2816 off, 2817 on (8 x 8) | centred at (150, row y) | 0, 0 [static] |
| sliders | 2846 left end, 2847 bar piece, 2848 right end, 2849 knob | from (150, row y), centred | row's shade [static] |

The original draws the in-game menu over the running frame (3D view, HUD,
weapon) without darkening it [static] [oracle sw/pause-main-0].

WT's tiles 2324 and 2366 differ from SW's; WT's 2366 reads WANTON
DESTRUCTION. Every other tile of this document is the same in the three
editions; TD changes none of them [data] [oracle wt/menu-main-0].

### 1.3 The cursor

The row the cursor is on is not recoloured. The cursor is the yin-yang,
animated tile 2870 (frames 2870-2884, 58 to 18 pixels wide, 48 high:
`picanm` 14 extra frames, forward, speed 2, so frame (`totalclock` >> 2)
mod 15, a full turn in 60 clock units) [data]. For a row with text at
(x, y) it is drawn centred at (x - 16, y + 4) at zoom 1/2, shade 2, pal 0
[static]: frame 0 covers x - 30 .. x - 2, y - 8 .. y + 15 [oracle
sw/menu-episode-0]. 16 is a quarter of tile 2870's width plus 2 [static].

### 1.4 Menus

Titles (the bar's text) are in the large font, centred on the screen at
y 5; rows are left-aligned at their x [static].

| Menu | Title | Rows: font, position | Notes |
|---|---|---|---|
| main | none: header 2366 | large font, x 55, y 32 + 17 k: New Game, Load Game, Save Game, Options, Cool Stuff, Quit | Save Game is off at the menu level, in demos, in multiplayer and while dead; Load Game off in multiplayer [static] [oracle sw/menu-main-0] |
| episode | Episode | large font at (30, 46) and (30, 78); under each a subtitle in the menu font at (30, 63) and (30, 96), shade 1, pal 16 | [static] [oracle sw/menu-episode-0] |
| skill | Skill | large font, x 30, y 46, 62, 78, 94 | the cursor first opens on row 2 [static] [oracle sw/menu-skill-2] |
| options | Options | menu font, x 30, y 30 + 10 n (n = 0..11) | values at x 150 [static] [oracle sw/menu-options-0] |
| sound | Sound | menu font: Music, Music Volume, Sounds, Sound Volume, Ambience, Flip Stereo | [oracle sw/menu-sound-0] |
| load, save | Load Game, Save Game | 10 slots: the slot's description in the menu font at (9, 28 + 13 k), shade 1, pal 16; the saved picture (160 x 100) in the frame, or 2922 with "Empty" at (211, 78); under it "Level n, Skill s" at (159, 136) | [static] [oracle sw/menu-load-0] |
| quit | none | one line "PRESS (Y) TO QUIT, (N) TO FIGHT ON." in the menu font, centred, shade 1, pal 16 | [static] |

Row shades and pals [static]: rows in the large font shade 0, pal 0; rows
in the menu font shade 0, pal 16; a row that cannot be chosen shade 20 in
either font; the selected row as the others.

### 1.5 Loading screen

Before a map loads: the menu-level background (2324 at shade 20), "ENTERING"
(a demo: "DEMO") centred at y 170, the level's name (a user map: its file
name) centred at y 180, both in the menu font, shade 1, pal 16 [static]
[oracle sw/loading-1]. Loading or saving a game from the menus shows
"Loading..." or "Saving..." the same way at y 170 over the same background
[static].

### 1.6 End-of-level screen (single player and co-operative)

After a level ends (and after the boss cutscenes, `sw-audio.md` 7): effects
and music stop, CD track 3 loops (`sw-audio.md` 6) [static]. Over 5120, all
in the menu font with shade 1 [static] [oracle sw/bonus, wt/bonus]:

| Text | Position | Pal |
|---|---|---|
| the level's name (a user map: its file name) | centred, y 20 | 19 |
| Completed | centred, y 30 | 19 |
| `Your Time:  m : ss` (the level's play time; m padded to 2 characters with a space; seconds 2 digits) | x 60, y 50 | 16 |
| `3D Realms Best Time:  ` + the level's best time (table 4.3) | x 40, y 70 | 16 |
| `Par Time:  ` + the level's par time (table 4.3) | x 40, y 90 | 16 |
| `Secrets:  a / b` | x 60, y 110 | 16 |
| `Kills:  a / b` | x 60, y 130 | 16 |
| Press SPACE to continue | centred, y 185 | 19 |

A user map has no best and par lines, and Secrets and Kills move up to y 70
and 90. Secrets and kills are the first player's. Play time counts 3 per
game tick, shown in whole seconds [static].

The figure stands (frames 5121, 5122, 5123, 5122, 50 clock units each,
repeating). The first press of a button picks one of three moves with the
C library generator, plays it once and ends the screen when it is done:
punch, frames 5121 + 0..12 at 8 units each, then 5121 + 14 for 90 (194
units); kick, the same from 5136 (194); grab, 5151 + 0..9 at 20 each, then
5151 + 9 for 90 (290). The third frame of each move plays a sound: punch
entry 263 (SWYELL06.VOC), kick 262 (SWYELL05.VOC), grab 478 (JG2001.VOC)
[static].

### 1.7 Multiplayer totals (WangBang)

Over 5114: "MULTIPLAYER TOTALS" centred at y 68 and "PRESS SPACE BAR TO
CONTINUE" centred at y 189 in the menu font, shade 0, pal 0; a table in the
small font, corner-placed, every character advancing 4 pixels whatever
its width: a header "  NAME         1     2     3     4     5     6     7    8     KILLS"
at (20, 85), one row per player from y 99 in steps of 9 (number, then the
name in the player's colour pal from x 20, kills of each other player at
x 80 + 24 j, the player's own column and team mates' in pal 20), a
"   DEATHS" row, and each player's kill total at x 280. A button press ends
it [static]. Co-operative games show the end-of-level screen instead
[static].

### 1.8 Message lines

Single player (and the local player's own events): one line, the newest
replacing the last, centred on the screen at y 40, in the menu font, shade
0, pal 0, corner-placed, for 3 s (360 clock units), shown only when the
Messages option is on [static] [oracle sw/message]. The pause key's "Game
Paused" is centred at y 100 and stays until unpaused [static].

Multiplayer chat and kill messages are a separate list: up to 6 lines,
newest at the bottom, the bottom line at y 142 and each older one 6 above,
centred, in the small font drawn centred (section 2), shade -128, pal 17;
each lives 180 game ticks (4.5 s) and, when the view has no border (screen
size 3 or less), its last 4 ticks are drawn translucent (the last 2 with
the reversed translucency) [static].

## 2. Fonts

Three fonts, the same tiles and sizes in all three editions [data]:

| Font | Tiles | Characters | Space | After each glyph | Drawn | Heights |
|---|---|---|---|---|---|---|
| menu | 4608..4701 | `!` (33) .. `~` (126) in ASCII order: char c is tile 4608 + c - 33 | advance 4, no tile | its width | centred | 7; 8 for `; Q p q y`; 9 for `g j` |
| small | 2930..3023 | the same order: tile 2930 + c - 33 | advance 4, no tile | its width (the totals table: 4) | centred in menus and chat, corner in the totals table | 5; 6 for `$ Q g j p q y` |
| large | 3706..3731 `A`..`Z`, 3732..3741 `0`..`9` | lower case drawn as upper case; any other character is skipped (no advance) | advance 10, no tile | its width + 1 | corner | 15; 16 for `Z` |

A character outside 32..126 ends a menu-font or small-font text [static].
Widths include the 1 that follows each large glyph only in the advance,
not in the table [data]:

| Font | Widths |
|---|---|
| menu | `!`4 `"`7 `#`10 `$`9 `%`9 `&`9 `'`4 `(`6 `)`6 `*`9 `+`7 `,`4 `-`7 `.`4 `/`9 `0`9 `1`6 `2`-`9` 9 `:`4 `;`4 `<`7 `=`7 `>`7 `?`8 `@`9 `A`-`H` 9 `I`6 `J`-`S` 9 `T`8 `U`-`X` 9 `Y`8 `Z`9 `[`6 `\`9 `]`6 `^`10 `_`7 `` ` ``4 `a`-`f` 9 `g`8 `h`9 `i`6 `j` `k` 9 `l`5 `m`-`r` 9 `s`7 `t`6 `u`-`x` 9 `y`8 `z`8 `{`7 `\|`4 `}`7 `~`7 |
| small | 4 except `!`2 `#`5 `'`3 `(`3 `)`3 `,`3 `.`2 `:`2 `;`3 `M`6 `W`6 `_`5 `` ` ``3 `i`2 `j`3 `l`2 `\|`2 `~`5 |
| large | `A`18 `B`18 `C`16 `D`17 `E`16 `F`16 `G`16 `H`19 `I`10 `J`16 `K`16 `L`16 `M`27 `N`20 `O`17 `P`14 `Q`20 `R`18 `S`15 `T`20 `U`20 `V`18 `W`26 `X`22 `Y`19 `Z`17 `0`17 `1`10 `2`15 `3`14 `4`18 `5`14 `6`16 `7`14 `8`14 `9`16 |

Width of a text: the menu and small fonts sum the glyph widths and 4 per
space; the large font sums (width + 1) per glyph and 10 per space, so it
counts one pixel after the last glyph [static]. Worked values: large
"Episode" 112 (title at x 104), "Load Game" 163, "No Pain, No Gain" 242;
menu "Press SPACE to continue" 179 (x 70), "You need a RED key for this
door." 247 (x 36) [data].

**Draw origin** [data]: the menu font is drawn centred, but its tiles'
offsets put the top-left at the drawing point for 91 of the 94 glyphs; `g`
is one pixel higher, `s` and `t` one pixel right. The small font drawn
centred has its top-left at the point minus (2, 2) for 89 glyphs, minus
(1, 2) for 3, minus (2, 3) for 2; the totals table draws it from the
corner. The large font is drawn from the corner.

**Colours** [static] [oracle]: pal 16 makes the menu font white
(menus, rows, details, the end-of-level rows); pal 19 red (end-of-level
title and prompt); pal 0 a pale blue (message line); pal 17 white for the
small font (chat). The large font is drawn with pal 0 (dark red); a row's
pal is never applied to it.

## 3. Behaviour

**Input** [static]: up and down move the cursor with wrap, passing over
rows that cannot be chosen and value-only rows; left and right change the
row's slider; a held direction repeats at most once every 11 clock units;
the choose and back buttons act once per press. Back leaves to the parent
menu; at the root it leaves the menus (in play the game resumes; at the
menu level the main menu reopens). The main menu's cursor is put on row 0
each time the menus open; every other menu keeps its cursor where it was
left for the rest of the program (the skill menu starts on row 2, the save
menu follows the last load and the load menu the last save).

**Sounds** [static], all listener sounds (`sw-audio.md` 3.1) at the
entry's pitch range (`sw-audio.md` 2); a sound is not started again while
the same kind is still playing:

| Event | Entry |
|---|---|
| cursor moved (any direction, sliders included) | 2, THROW.VOC (pitch -100..100) |
| row chosen | 1, SWRDSTR1.VOC (pitch -200..200) |
| back | 1, SWRDSTR1.VOC |
| back at the root (the menus close) | 1, SWRDSTR1.VOC, and 3, STRCLNK.VOC |
| skill chosen: the voice of that skill, and the game starts only when it has ended | Tiny grasshopper 248 GHOP07.VOC; I Have No Fear 368 NOFEAR01.VOC; Who Wants Wang 349 WWANG11.VOC; No Pain, No Gain 369 NOPAIN.VOC |

**New game** [static]: the episode row chosen gives the start slot: first
episode level 1, second level 5; the skill row gives the skill 0..3.

**Music** (`sw-audio.md` 6, `sw-data.md` 7) [static]: track 2 loops from
the logo screen through the intro and the menu level (requested with
"keep", so it does not restart); in play the menus do not change the
music, and opening them pauses the game in single player only; the
end-of-level screen and the multiplayer totals play track 3 (restart); the
credits track 14.

## 4. Texts

Texts are given as the original shows them; a large-font text shows in
capitals and without the characters the font lacks [static] [oracle].

### 4.1 Menus (all editions)

Main: New Game, Load Game, Save Game, Options, Cool Stuff, Quit. Titles:
Episode, Skill, Options, Sound, Screen, Input, Player, Kid Mode, Mouse,
Network Game, Net Options, Load Game, Save Game. Options rows: Screen Menu,
Sound Menu, Input Menu, Player Menu, Kid Mode, Messages, Shadows, Auto
Run, Crosshair, Auto-Aiming, Voxel Sprites, Level Stats. Sound rows:
Music, Music Volume, Sounds, Sound Volume, Ambience, Flip Stereo. Network
game rows: Game Type (WangBang (spawn), WangBang (no spawn), Cooperative),
Level (shown as `Lnn: <level name>`), Markers, Kill Limit (Infinite, 10 ..
100), Time Limit (Infinite, `n Minutes`), Other Options, Start Game; its
Net Options: Monsters (No Monsters, Easy, Normal, Hard, Insane!), Team
Play, Hurt Teammate, Play with Nuke; Player: Player Name, Player Color
(Brown, Gray, Purple, Red, Yellow, Olive, Green, Blue). Busy lines:
Loading..., Saving...; empty slot: Empty; quit: PRESS (Y) TO QUIT, (N) TO
FIGHT ON. [static]

### 4.2 Skills and episodes

Skills 0..3 [static]: Tiny grasshopper; I Have No Fear; Who Wants Wang;
No Pain, No Gain (large font: TINY GRASSHOPPER, ..., NO PAIN NO GAIN).

| Edition | Episode 1 (slots 1-4) | Episode 2 (from slot 5) |
|---|---|---|
| SW | Enter the Wang / Four levels (Shareware Version) | Code of Honor / Eighteen levels (Full Version Only) [static] |
| WT | Enter the Wang / Four levels (Shareware Version) | Wanton Destr / Twelve levels (Full Version Only) [static] [oracle wt/menu-episode-1] |
| TD | Enter the Wang / as SW | Twin Dragon [data `dragon/README.TXT`: the add-on's own program names the episode Twin Dragon]; its subtitle is not in the data |

The oracle runs TD as SW with the add-on's files (`sw-oracle-fixtures.md`
2), so it shows SW's episode and level names [oracle td/menu-episode-1,
td/loading-5]. **Proposal**: the TD cart shows the add-on's names (this
table and 4.3), with SW's second subtitle.

The subtitles (35 and 33 characters) are longer than the format's 31.

### 4.3 Level names, best and par times

Level slots of the table (`sw-data.md` 6) [static]; TD's names from
`dragon/README.TXT` [data], its other slots SW's; best and par times the
same in SW and WT, none known for TD's maps:

| Slot | File | SW | WT | TD | Best | Par |
|---:|---|---|---|---|---|---|
| 1 | `$BULLET` | Seppuku Station | as SW | as SW | 0 : 55 | 5 : 00 |
| 2 | `$DOZER` | Zilla Construction | as SW | as SW | 4 : 59 | 8 : 00 |
| 3 | `$SHRINE` | Master Leep's Temple | as SW | as SW | 3 : 16 | 10 : 00 |
| 4 | `$WOODS` | Dark Woods of the Serpent | as SW | as SW | 7 : 06 | 16 : 00 |
| 5 | `$WHIRL` | Rising Son | Chinatown | Home Sweet Home | 5 : 30 | 10 : 00 |
| 6 | `$TANK` | Killing Fields | Monastary | City of Dispair | 1 : 46 | 4 : 00 |
| 7 | `$BOAT` | Hara-Kiri Harbor | Trolly Yard | Emergency Room | 1 : 56 | 4 : 00 |
| 8 | `$GARDEN` | Zilla's Villa | Resturant | Hide and Seek | 1 : 06 | 2 : 00 |
| 9 | `$OUTPOST` | Monastery | Skyscraper | Warehouse Madness | 1 : 23 | 3 : 00 |
| 10 | `$HIDTEMP` | Raider of the Lost Wang | Airplane | Weapons Research Center | 2 : 05 | 4 : 10 |
| 11 | `$PLAX1` | Sumo Sky Palace | Military Base | Toxic Waste Facility | 6 : 32 | 12 : 00 |
| 12 | `$BATH` | Bath House | Train | Silver Bullet | 10 : 00 | 10 : 00 |
| 13 | `$AIRPORT` | Unfriendly Skies | Auto Factory | Fishing Village | 2 : 59 | 6 : 00 |
| 14 | `$REFINER` | Crude Oil | as SW | Secret Garden | 2 : 40 | 5 : 00 |
| 15 | `$NEWMINE` | Coolie Mines | as SW | Hung Lo's Fortress | 2 : 48 | 6 : 00 |
| 16 | `$SUBBASE` | Subpen 7 | as SW | as SW | 2 : 02 | 4 : 00 |
| 17 | `$ROCK` | The Great Escape | as SW | as SW | 3 : 18 | 6 : 00 |
| 18 | `$YAMATO` | Floating Fortress | as SW | as SW | 11 : 38 | 20 : 00 |
| 19 | `$SEABASE` | Water Torture | as SW | as SW | 5 : 07 | 10 : 00 |
| 20 | `$VOLCANO` | Stone Rain | Skyline | Hung Lo's Palace | 9 : 15 | 20 : 00 |
| 21 | `$SHORE` | Shanghai Shipwreck | Redwood Forest | Prison Camp (secret level) | 3 : 58 | 8 : 00 |
| 22 | `$AUTO` | Auto Maul | The Docks | as SW | 4 : 07 | 8 : 00 |
| 23 | `TANK` | Heavy Metal (DM only) | Waterfight (DM only) | Ninja Training Camp (dm) | 10 : 00 | 10 : 00 |
| 24 | `$DMWOODS` | Ripper Valley (DM only) | Wanton DM 1 (DM only) | The Morgue/mortuary (dm) | 10 : 00 | 10 : 00 |
| 25 | `$DMSHRIN` | House of Wang (DM only) | Wanton DM 2 (DM only) | Island Caves (dm) | 10 : 00 | 10 : 00 |
| 26 | `$RUSH` | Lo Wang Rally (DM only) | as SW | as SW | 10 : 00 | 10 : 00 |
| 27 | `SHOTGUN` | Ruins of the Ronin (CTF) | Wanton CTF (CTF) | as SW | 10 : 00 | 10 : 00 |
| 28 | `$DMDROP` | Killing Fields (CTF) | as SW | as SW | 10 : 00 | 10 : 00 |

The spellings are the editions' own ("Monastary", "Resturant", "Trolly",
"Dispair"). WT's four extra maps (`WDCTF`, `WDDM01`-`WDDM03`) are user maps
and show their file names [static]. Slot 0 (the title map) has the name
" " [static].

### 4.4 End-of-level labels

Completed; `Your Time:  `; `3D Realms Best Time:  `; `Par Time:  `;
`Secrets:  `; `Kills:  `; ` / `; Press SPACE to continue (1.6) [static].

### 4.5 Message lines

The game passes each line's text (as for Blood, `blood-view.md` 5.7); the
texts are game data in `game/sw` and are not part of the UI section. Kinds
[static]: pickups, the item's name as the game has it (weapons and
ammunition in mixed case, e.g. "Riot Gun", "Shotshells", "UZI Submachine
Gun", "20 Missiles"; inventory in capitals, e.g. "PORTABLE MEDKIT", "SMOKE
BOMB"; keys "Got the RED key!" .. "Got the BRONZE master key!"), "No
<item>" when using an item not held, the key-door lines "You need a
<COLOUR> key for this door." (RED, BLUE, GREEN, YELLOW, GOLD, SILVER,
BRONZE), "This only opens in single play.", "Press SPACE to restart"
(dead), "Out of Sticky Bombs!", "Weapon Holstered", "Run mode ON" /
"OFF", "Mouse Aiming On" / "Off", "Screen Captured", cheat confirmations.
All characters are in the menu font; a key-door line is 247 pixels wide
[data]. Multiplayer kill messages (up to about 60 characters) go to the
chat list (1.8).

## 5. Filling the UI section

What each slot of the format takes from Shadow Warrior, as far as the
format can carry it; gaps are numbered G1.. in section 6.

### 5.1 Fonts

The format needs 96 consecutive glyph tiles from character 32, with a
glyph of width 0 drawing nothing and not advancing. None of SW's fonts is
laid out that way (G1).

**Proposal** (cook): build the three fonts as new glyph tiles, as Blood's
shareware fonts are built (`n64-ui.md` 3), at tile numbers that are empty
in all three editions [data] and that the game never names [static]:

| Format font | Glyph tiles | Glyph 0 (space) | Glyphs 1..94 | Glyph 95 | Spacing | Line height | Cell |
|---|---|---|---|---|---|---|---|
| 0 menu | 5263..5358 | blank, 4 wide | copies of 4608..4701 | none (width 0) | 0 | 9 | 10 |
| 1 large | 5525..5620 | blank, 9 wide | `0`-`9`: copies of 3732..3741; `A`-`Z` and `a`-`z`: copies of 3706..3731; others width 0 | none | 1 | 16 | 27 |
| 2 small | 2929..3024 (2929 empty in the data) | blank 4 wide at 2929 | 2930..3023 in place | none | 0 | 6 | 6 |

A blank is a transparent tile of that width. With spacing 1 the large
font advances width + 1 per glyph and 9 + 1 = 10 per space, as the
original. Drawn from the corner, the menu font's `g` sits one pixel lower
and `s`, `t` one pixel further left than the original's (section 2;
accepted, or the cook pads those copies). The format's width rule drops
the large font's trailing pixel, so centred large text sits half a pixel
left of the original's (accepted). Tiles 2929 and 3024 are empty (0 x 0)
in all three editions [data], so the small font's glyph 95 has width 0
and glyph 0 is the one tile the cook adds there.

### 5.2 Pictures

| Id | Tile | x, y | Shade | Pal | Layer | Stat | Zoom | Source |
|---|---|---|---|---|---|---:|---|---|
| 0 TITLE | 2324 | 0, 0 | 0 | 0 | 0 view | 90 (2 + 8 + 16 + 64) | 65536 | 1.2 |
| 1 MENU | 2324 | 0, 0 | 20 | 0 | 0 view | 90 | 65536 | 1.2 |
| 2 BANNER | 2427 | 10, 2 | 2 | 0 | 0 view | 26 (2 + 8 + 16) | 65536 | 1.2 |
| 3 DIM | -1 | | | | | | | the original does not darken the game under its menus (1.2) |

Shade 0 of pal 0 is the identity, so TITLE equals the original's title
picture [data `sw-derived/palookup.bin`]. WT's cart gets its own 2324 from
its tiles; no per-edition look is needed. The main menu's header 2366
has no slot (G4); the logo screen has none (G9).

### 5.3 Styles

| Id | Font | Shade | Pal | Flags | Source |
|---|---|---|---|---|---|
| 0 BANNER | 1 large | 0 | 0 | 0 | 1.4 (no shadow in the original) |
| 1 ITEM | 1 large | 0 | 0 | 0 | main, episode and skill rows (1.4); the options rows are menu font in the original (G6) |
| 2 SELECT | 1 large | 0 | 0 | 0 | the original does not change the row (1.3); the cursor is G3 |
| 3 OFF | 1 large | 20 | 0 | 0 | 1.4 |
| 4 DETAIL | 0 menu | 1 | 16 | 0 | episode subtitles, slot texts (1.4) |
| 5 BUSY | 0 menu | 1 | 16 | 0 | "Loading..." (1.5) |
| 6 PROMPT | 0 menu | 1 | 19 | 0; **Proposal**: blink (4), shift 6, as Blood | the end-of-level prompt (1.6); the original has no title prompt |
| 7 MESSAGE | 0 menu | (per line: 0) | (per line: 0) | 0 | 1.8 |

With ITEM in the large font the cook's glyph check (every string character
in ITEM's font) refuses strings with `. , : / ' - ( ) !` (G7).

### 5.4 Layout

The format draws text 1:1 on the 320 x 240 top layer; the original draws it
scaled from 320 x 200 (G2). The values below are the original's y x 1.2,
rounded, so the lines sit where the original's do; the glyphs are then
1 / 1.2 of the original's height.

| Id | Name | Value | Source |
|---:|---|---:|---|
| 0 | PROMPT_Y | 216 | **Proposal**: the loading screen's second line (180) |
| 1 | BANNER_Y | 6 | title text y 5 (1.4) |
| 2 | BANNER_W | 280 | **Proposal**: the bar's inside width; every title of 4.1 fits (widest "Network Game" 231) [data] |
| 3 | ITEM_X | 160 | the original's lists are left-aligned at x 55 / 30 (G5) |
| 4 | ITEM_Y | 55 | episode and skill first row 46 (main menu 32: 38) |
| 5 | ITEM_STEP | 19 | skill rows 16 apart (main 17: 20; episode 32: 38) |
| 6 | ITEM_ROWS | 7 | |
| 7 | OPT_LABEL_X | 30 | 1.4 |
| 8 | OPT_VALUE_X | 290 | **Proposal**: the original's values start at x 150, left-aligned (G5) |
| 9 | SLOT_Y | 34 | slot text y 28 |
| 10 | SLOT_STEP | 16 | 13 |
| 11 | SLOT_NUM_X | 9 | the original shows no slot numbers (G10) |
| 12 | SLOT_TEXT_X | 9 | 1.4 |
| 13 | SLOT_DETAIL_DY | 8 | the original shows "Level n, Skill s" beside the slots (G10) |
| 14 | NOTE_Y | 204 | **Proposal**: the busy line's place |
| 15 | STAT_Y | 60 | first row y 50 (1.6) |
| 16 | STAT_STEP | 24 | 20 |
| 17 | STAT_LABEL_X | 60 | 1.6 |
| 18 | STAT_VALUE_X | 200 | **Proposal**: the original prints label and value as one text (G8) |
| 19 | STAT_PROMPT_Y | 222 | y 185 |
| 20 | BUSY_Y | 204 | y 170 (1.5) |
| 21 | MSG_X | 0 | the original centres the line (G11) |
| 22 | MSG_Y | 48 | y 40 |
| 23 | MSG_LINES | 1 | one line, the newest replaces it |
| 24 | MSG_TIME | 360 | 3 s |
| 25 | MSG_SHADE_TOP | 0 | shade 0, no fading |
| 26 | MSG_SHADE_STEP | 0 | |
| 27 | MSG_SHADE_SPREAD | 0 | |
| 28 | TITLE_Y | -1 | the picture names the game |

### 5.5 Strings

The original's text where it has one [static]; "P" marks this project's
proposal in the original's style. The large font drops what it lacks
(5.3).

| Id | Text | Id | Text | Id | Text |
|---:|---|---:|---|---:|---|
| 0 PRESS_START | Press Start (P) | 11 EMPTY | Empty | 22 TURN | Turn Speed (P) |
| 1 MAIN | none: the header picture (G4); P: Main Menu | 12 DAMAGED | Damaged (P) | 23 LOOK | Look Speed (P) |
| 2 NEW_GAME | New Game | 13 NO_MEDIUM | No Save Medium (P) | 24 STANDARD | Standard (P) |
| 3 LOAD_GAME | Load Game | 14 SAVING | Saving... | 25 SWAPPED | Swapped (P) |
| 4 SAVE_GAME | Save Game | 15 LOADING | Loading... | 26 KILLS | Kills: |
| 5 OPTIONS | Options | 16 SAVED | Saved (P) | 27 SECRETS | Secrets: |
| 6 RESUME | Resume (P); the original's back button | 17 SAVE_FAILED | Save Failed (P) | 28 TIME | Your Time: |
| 7 QUIT | Quit | 18 LOAD_FAILED | Load Failed (P) | 29, 30 | unused |
| 8 EPISODE | Episode | 19 FX | Sound Volume | 31 OF | ` / ` |
| 9 SKILL | Skill | 20 MUSIC | Music Volume | 71 TITLE | Shadow Warrior; WT Wanton Destruction; TD Twin Dragon (not drawn: TITLE_Y -1) |
| 10 PAUSED | Game Paused (the pause key's line, 1.8); the in-game root is the main menu with its header | 21 CONTROLS | Input (P: Controls) | 72 OTHER_CART | Other Cart (P) |

Multiplayer (32..70), where the original has a text: MULTIPLAYER Network
Game; MODE Game Type; COOP Cooperative; BLOODBATH WangBang (spawn);
NO_RESPAWN WangBang (no spawn); TEAMS Team Play; MAP Level; MONSTERS
Monsters; NONE No Monsters; MARKERS Markers; FF Hurt Teammate; FRAG_LIMIT
Kill Limit; TIME_LIMIT Time Limit; MINUTES " Minutes"; START Start Game;
MATCH_OVER MULTIPLAYER TOTALS; FRAGS KILLS; DEATHS DEATHS; AGAIN PRESS
SPACE BAR TO CONTINUE (too long for 31: P "Start: Again   B: Quit"). The
rest (PLAYERS, ON, OFF, RESPAWN, WEAPONS, ITEMS, PERMANENT, SPAWN, RANDOM,
NEAR_WEAPONS, AWAY, KEYS, LOST, KEPT, SHARED, PLAYER, READY, NO_PAD, RED,
BLUE, 73..92) have no counterpart: P, the same words in the original's
mixed case ("Players", "On", "Off", ...).

Cart id: SW 0, or the D28 cart numbering when the cook gives the three
carts ids (the format's ids name Blood's carts only).

### 5.6 Run-time names (`b64_ui`)

Episodes, skills and level titles come from the game at run time: 4.2 and
4.3 per edition. Skill names in the large font: "No Pain, No Gain" shows
as NO PAIN NO GAIN (the original does the same) [oracle sw/menu-skill-2].

## 6. What the format lacks for Shadow Warrior

| # | Need | Original | Workaround in 5 |
|---|---|---|---|
| G1 | glyph tiles not in one run from character 32; a space that advances without a tile; lower case drawn with upper-case glyphs; characters a font skips | section 2 | cook-built glyph tiles (5.1) |
| G2 | text on the 320 x 200 view layer (y x 1.2), the scale of every picture and text of the original | 0 | y x 1.2 positions, 1:1 glyphs (5.4) |
| G3 | a cursor picture: an animated tile at zoom 1/2, placed relative to the row (x - 16, y + 4) | 1.3 | none: SELECT = ITEM, so the chosen row is not marked |
| G4 | a per-screen header picture instead of a banner text: the main and in-game root menus show 2366 at centre (160, 15) | 1.2 | banner bar with a text |
| G5 | left-aligned lists at a per-menu x and y (main 55, 32, step 17; episode and skill 30, 46, steps 32 and 16) | 1.4 | centred lists |
| G6 | a font per screen: large-font lists, menu-font option rows | 1.4 | one ITEM font |
| G7 | a string check that allows characters the style's font skips | 2 | strings without those characters, or ITEM in the menu font |
| G8 | statistics as single texts, and two banner lines (level name, "Completed"), best and par time rows, the animated figure and its sounds | 1.6 | label / value rows |
| G9 | a logo screen with its own palette (`3DREALMS.PAL`) before the title | 1.1 | none |
| G10 | a save screen of 10 slots with a picture of the saved view, description and "Level n, Skill s" beside it | 1.4 | the format's slot list |
| G11 | a centred message line | 1.8 | left-aligned at MSG_X |
| G12 | menu sounds: move, choose, back, close; a voice per skill before the game starts | 3 | none |
| G13 | a loading screen (background, two centred lines) | 1.5 | none |
| G14 | a second line under an episode row (subtitle) | 1.4 | none |
| G15 | a fixed advance per character (the totals table's 4) and a chat list (6 lines, centred, bottom-up, translucent at the end) | 1.7, 1.8 | none |
| G16 | strings over 31 characters (episode subtitles 35, the quit line 35) | 4 | shortened |

## 7. Options the original has

The original's options are PC settings (screen size, border tile,
brightness, panel scale, video modes, mouse, key and controller binding,
kid mode, voxels, shadows, crosshair, auto-aim, auto-run, messages, level
stats, music and sound switches and volumes, ambience, stereo flip)
[static]. Those with a counterpart on the cart: Sound Volume and Music
Volume (EFFECTS VOLUME, MUSIC VOLUME, 0..15: the original's sliders have 16
steps) [static].

## 8. Proposal summary for the clean side

Section 5 as given makes a UI section the current format accepts except
for G7 (the large-font ITEM refuses punctuated strings): either take ITEM,
SELECT and OFF in font 0 (the menu font) until the format allows skipped
characters, or add that rule to the cook's check. G1 needs no format change
(cook-built tiles). G2 to G6 decide how close the cart's menus look to the
original; G3 (the cursor) and G4 (the header) are the two the eye notices
first [oracle sw/menu-main-0].

## 9. Picture fixtures

`$B64_WORK/fixtures/sw/ui/<game>/<screen>-<w>x<h>.png` (8-bit indexed, the
palette shown) with a `.ui` text beside each (the screen, its arguments,
the frame size, `totalclock`, and for menus the rows with their position,
text and whether they can be chosen), and `manifest.json` (oracle build,
patches, data hashes, every file's SHA-256). Made by `test/oracle/sw/ui.py
pics` with the oracle command `uipic` (patch 0060): each screen is drawn by
the game's own front-end code at `totalclock` 0 (cursor frame 0), at 320 x
200 and 640 x 480; screens after a map at 640 x 480 only.

| Game | Screens |
|---|---|
| sw | logo, title, menu-main-0, menu-episode-0, menu-skill-2, menu-options-0, menu-sound-0, menu-load-0, loading-1; after 100 ticks of `$BULLET` (god mode, so no damage tint): pause-main-0 (the in-game menu over the frame), message (a key-door line), bonus |
| td | title, menu-main-0, menu-episode-1, loading-5 |
| wt | logo, title, menu-main-0, menu-episode-1, loading-5; after 100 ticks of `$WHIRL`: bonus |

`bonus` is the end-of-level screen's first frame for the map played (play
time 2 s; SW secrets 0 / 6, kills 0 / 50; WT 0 / 7, 0 / 50) [oracle].

## 10. Main's rulings (2026-12-06)

- **First step:** section 5's mapping in the current format, with G7 taken
  as "ITEM, SELECT and OFF in font 0 (the menu font)", so the SW front end
  runs at once.
- **Then, in the format, cook and engine:** G3 (cursor picture), G4
  (per-screen header picture), G5 (per-menu list origin, left-aligned), G6
  (a font per screen), G7 (skipped characters allowed), G9 (logo screen with
  its own palette), G11 (centred message line), G12 (menu sounds and the
  skill voice before the game starts), G13 (loading screen), G14 (episode
  subtitles), G16 (strings up to 40 characters), G8 (the end-of-level screen
  as the original lays it out, with its animated figure and sounds).
- **Not now:** G10 (a save picture per slot costs memory per slot) and G15
  (the chat list, with online play).
- **Twin Dragon's cart** shows the add-on's own names (episode "Twin
  Dragon" and its level names from `dragon/README.TXT`), not SW's.
