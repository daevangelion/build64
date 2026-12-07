# build64 player manual

How to play **Blood**, **Shadow Warrior** and the **Duke Nukem 3D**
preview on the Nintendo 64 with a build64 ROM
([BUILDING.md](BUILDING.md) makes one). They use the same front end.

## Hardware and emulators

- **Memory**: a stock 4 MiB Nintendo 64 runs all three games. An Expansion Pak
  is optional: it adds the RESOLUTION option (640x240 and 640x400), and
  Shadow Warrior uses it for full-resolution world textures (without it,
  its world textures are drawn at half resolution).
- **Saves**: the cartridge's 128 KiB FlashRAM. The ROM header declares it
  (libdragon's homebrew header and the EverDrive-64 ROM configuration), so
  emulators and flashcarts that read the header give the ROM a FlashRAM
  save. Without one the save and load lists show NO SAVE MEDIUM.
- **Emulator**: developed and tested on ares in its 4 MiB mode.
- **Controllers**: one per player, ports 1 to 4.

## Controls in play: Blood

| N64 pad | Action |
| --- | --- |
| Control stick up / down | move forward / back |
| Control stick left / right | turn |
| C-left / C-right (hold) | strafe |
| C-up / C-down (hold) | look up / down; both together: centre the view |
| A (hold) | jump |
| B | use (open doors, press switches) |
| L (hold) | crouch |
| Z (hold) | fire |
| R (hold) | alternate fire |
| D-pad left / right | previous / next weapon |
| D-pad up / down | previous item / use the item |
| START | pause menu |

**SETTINGS > CONTROLS > LAYOUT SWAPPED** exchanges Z and R (fire on R, alternate
fire on Z).

## Controls in play: Shadow Warrior

Shadow Warrior has no alternate fire, so **R** is a shift: hold it for the
second function of a button.

| N64 pad | Action | With R held |
| --- | --- | --- |
| Control stick up / down | move forward / back | |
| Control stick left / right | turn | |
| C-left / C-right (hold) | strafe | medkit / night vision |
| C-up / C-down (hold) | aim up / down; both together: centre the view | look up / down |
| A (hold) | jump | run lock on / off |
| B | use (open doors, press switches) | |
| L (hold) | crouch | crawl lock on / off |
| Z (hold) | fire | fire |
| D-pad left / right | previous / next weapon | previous / next item |
| D-pad up | weapon mode | turn round (180 degrees) |
| D-pad down | use the selected item | holster the weapon |
| START | pause menu | |

Smoke, gas and flash bombs and caltrops are items: choose them with R +
D-pad left / right and use them with D-pad down. Full stick already runs;
the run lock switches the game's own running mode, which also changes swim
speed. **SWAPPED** exchanges Z and R as in Blood.

## Controls in play: Duke Nukem 3D

| N64 pad | Action | With R held |
| --- | --- | --- |
| Control stick | move forward / back or turn | |
| C-left / C-right | strafe | look left / right |
| C-up / C-down | aim up / down; both together centre the view | look up / down |
| A / B / L | jump / use / crouch | night vision / medkit / jetpack |
| Z | fire | fire |
| D-pad left / right | previous / next weapon | previous / next item |
| D-pad up / down | quick kick / use the selected item | turn round / holster |
| START | pause menu | |

## Menus

In every menu: up / down (D-pad or stick) choose, **A** or **START**
selects, **B** goes back.

- **Title**: PRESS START.
- **Main menu**: NEW GAME (episode, then difficulty), LOAD GAME,
  MULTIPLAYER, SETTINGS. A shareware build only lets you select levels
  included in the shareware episode.
- **Multiplayer**: SPLIT SCREEN (a match on this console, below) and
  ONLINE (a server on the network). Without a network link ONLINE is dimmed,
  cannot be chosen and a line under it says NO NETWORK LINK.
- **Pause** (START in play): RESUME, SAVE GAME, LOAD GAME, SETTINGS, QUIT TO
  TITLE. START or B resumes.
- **Settings** (the same from the main menu and the pause menu): three
  pages, VIDEO, AUDIO and CONTROLS. MULTIPLAYER, SETTINGS and each page open
  on the row you left them on. On a page left / right change a value:
- **VIDEO**: TEXTURES (SMOOTH: filtered, the default; SHARP: the original's hard
  pixels), RESOLUTION (with an Expansion Pak: 320X240, 640X240, 640X400),
  SCREEN EDGE X and SCREEN EDGE Y 0 to 6 (move the HUD, messages and
  menu text in from the sides and from the top and bottom, up to 10% at
  6, for TVs that cut the picture's edges; the 3D view stays full; a
  white frame shows the edge while you change them: raise each until the
  frame is whole).
- **CROSSHAIR**: OFF, ORIGINAL (the game's half-transparent mark), WHITE
  (half-transparent white), or CONTRAST (white with a dark outline).
  Try WHITE or CONTRAST if the original colour is hard to see over
  composite video. **CROSSHAIR SIZE**: NORMAL (100%), LARGE (150%), or XL
  (200%). Size and SCREEN EDGE do not move the aim point. Shadow Warrior
  defaults to ORIGINAL; Blood and Duke default to OFF.
- **AUDIO**: EFFECTS VOLUME and MUSIC VOLUME 0 to 15.
- **CONTROLS**: LAYOUT STANDARD / SWAPPED, TURN SPEED and LOOK SPEED 1 to 9.
- **Level end**: KILLS, SECRETS and TIME; A or START goes on to the next
  level.

## Saving

There are **2 save slots**. Save from the pause menu (SAVE GAME), load from
the main or pause menu (LOAD GAME). A slot shows the level's title, its map
and the time played; EMPTY and DAMAGED slots cannot be loaded. Saving is
disabled in multiplayer, as in the original game.

A save holds what has changed since the level started and is compressed;
late in a busy level it can reach about 34 KB (Blood) or 18 KB (Shadow
Warrior) of the 48 KB a slot can hold.
If a save would not fit, SAVE TOO LARGE is shown and the slot keeps its
previous save.

Your options are kept on the cartridge's save memory and come back the next
time you switch on. They are written when you leave a SETTINGS page after changing
something, separately from your two saved games. If the record is damaged or
belongs to another cart, the defaults are used.

## Multiplayer (2 to 4 players, split screen)

MULTIPLAYER > SPLIT SCREEN on the main menu sets up a match on one console, one controller
per player, each with a part of the screen:

| Setting | Values |
| --- | --- |
| GAME | CO-OP, BLOODBATH, TEAMS |
| PLAYERS | 2 to 4 |
| EPISODE, MAP, DIFFICULTY | BloodBath and teams play the BloodBath episode's maps, co-op the others |
| MONSTERS | NONE, ON, RESPAWN |
| WEAPONS | NO RESPAWN, PERMANENT, RESPAWN, MARKERS |
| ITEMS | NO RESPAWN, RESPAWN, MARKERS |
| SPAWN | RANDOM, NEAR WEAPONS, AWAY FROM ENEMIES |
| FRIENDLY FIRE | OFF, ON |
| KEYS | LOST, KEPT, SHARED |
| DROP PACKS | OFF, ON: a dead player's weapons, ammo and items drop as one pack anyone can take for 30 seconds (default off; kept with your options) |
| FRAG LIMIT | OFF, 5 to 100 (BloodBath and teams; default 20) |
| TIME LIMIT | OFF, 5 to 60 minutes (BloodBath and teams; default off) |

START opens the join screen: each player's row shows READY when that
player's controller is connected (players 1 to n on ports 1 to n), and
PRESS START appears when all are. In play, player n uses controller n; any
player's START pauses the match and that player's controller runs the pause
menu. The options (controls layout, turn and look speed) apply to every
player. At the end of a match MATCH OVER shows each player's frags and
deaths (teams: RED and BLUE); START plays again, B quits.

Shadow Warrior uses the same screen with its own names: GAME is
Cooperative, WangBang (spawn), WangBang (no spawn) or Team Play, and its
multiplayer maps (the four WangBang maps and the two capture-the-flag
maps) appear only here, not in the single-player episode list.

## Shareware and registered ROMs

- **Blood shareware** (v1.11): episode 1, E1M1 to E1M8, with MIDI music.
- **Registered** (Blood 1.21 with Cryptic Passage): every episode, the
  Plasma Pak, the BloodBath maps and Cryptic Passage (68 maps; BB9 is left
  out), and the CD tracks as music.
- **Shadow Warrior shareware** (1.2): the first four levels ($BULLET,
  $DOZER, $SHRINE, $WOODS); MIDI music with an Expansion Pak.
- **Shadow Warrior** (your own copy): all 28 maps of the game, with its CD
  tracks as music.
- **Twin Dragon**: its own cart, its 16 maps in place of the same-named
  Shadow Warrior maps, with the other 12 slots as in Shadow Warrior.
- **Wanton Destruction**: its own cart, its 28 maps plus its four extra
  multiplayer maps (32 in all).
- **Duke Nukem 3D shareware** (v1.3d): L.A. Meltdown, E1L1 to E1L6, with
  MIDI music.
- **Duke Nukem 3D: Atomic Edition** (v1.5): all 41 maps and four episodes,
  using your own GOG data.
