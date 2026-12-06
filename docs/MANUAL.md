# build64 player manual

How to play **Blood** on the Nintendo 64 with a build64 ROM
([BUILDING.md](BUILDING.md) makes one).

## Hardware and emulators

- **Memory**: a stock 4 MiB Nintendo 64. The Expansion Pak is not used.
- **Saves**: the cartridge's 128 KiB FlashRAM. The ROM header declares it
  (libdragon's homebrew header and the EverDrive-64 ROM configuration), so
  emulators and flashcarts that read the header give the ROM a FlashRAM
  save. Without one the save and load lists show NO SAVE MEDIUM.
- **Emulator**: developed and tested on ares in its 4 MiB mode.
- **Controllers**: one per player, ports 1 to 4.

## Controls in play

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

**OPTIONS > CONTROLS > SWAPPED** exchanges Z and R (fire on R, alternate
fire on Z).

## Menus

In every menu: up / down (D-pad or stick) choose, **A** or **START**
selects, **B** goes back.

- **Title**: PRESS START.
- **Main menu**: NEW GAME (episode, then difficulty), LOAD GAME, OPTIONS,
  MULTIPLAYER. The shareware lists all four episodes but only the first has
  levels; the others cannot be chosen.
- **Pause** (START in play): RESUME, SAVE GAME, LOAD GAME, OPTIONS, QUIT TO
  TITLE. START or B resumes.
- **Options** (left / right change a value): EFFECTS VOLUME and MUSIC
  VOLUME 0 to 15, CONTROLS STANDARD / SWAPPED, TURN SPEED and LOOK SPEED 1
  to 9, TEXTURES (SMOOTH: filtered, the default; SHARP: the original's hard
  pixels), SCREEN EDGE X and SCREEN EDGE Y 0 to 6 (show the whole picture
  narrower and shorter, up to 10% in from each side at 6, for TVs that
  cut the picture's edges; a white frame round the picture shows its edge
  while you change them: raise each until the frame is whole).
- **Level end**: KILLS, SECRETS and TIME; A or START goes on to the next
  level.

## Saving

There are **2 save slots**. Save from the pause menu (SAVE GAME), load from
the main or pause menu (LOAD GAME). A slot shows the level's title, its map
and the time played; EMPTY and DAMAGED slots cannot be loaded. Saving is
disabled in multiplayer, as in the original game.

A save holds what has changed since the level started and is compressed;
late in a busy level it can reach about 34 KB of the 48 KB a slot can hold.
If a save would not fit, SAVE TOO LARGE is shown and the slot keeps its
previous save.

Your options are kept on the cartridge's save memory and come back the next
time you switch on. They are written when you leave OPTIONS after changing
something, separately from your two saved games. If the record is damaged or
belongs to another cart, the defaults are used.

## Multiplayer (2 to 4 players, split screen)

MULTIPLAYER on the main menu sets up a match on one console, one controller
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

## Shareware and registered ROMs

- **Shareware** (Blood v1.11): episode 1, E1M1 to E1M8; sound effects, no
  music; the shareware title picture.
- **Registered** (Blood 1.21 with Cryptic Passage): every episode, the
  Plasma Pak, the BloodBath maps and Cryptic Passage (68 maps; BB9 is left
  out), and the CD tracks as music.
