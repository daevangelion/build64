# Code frames per map and mode (CodeFit)

The code pool has 32 frames of 4 KiB (docs/architecture.md 4.1, section 6,
D18). This note records what each map and mode keeps in it, what loads on
top, the rules that make every combination fit, and the proof that checks
it for every map of every cart ROM.

## 1. Unit pages (cart ELF, merge of m8-netfix)

| unit | pages | bytes | built |
|---|---:|---:|---|
| front | 4 | 14,060 | -Os (was 5, 18,772 at -O2) |
| save | 3 | 11,748 | -Os (was 4, 15,892) |
| split | 2 | 4,800 | -O2 |
| bake | 3 | 12,180 | -O2 |
| mp | 1 | 2,768 | -Os (game) |
| mapload | 6 | 23,328 | -O2 |
| gstart | 7 | 26,034 | -Os (game, transient) |
| gsave | 2 | 6,059 | -Os (game, transient) |
| net | 15 | 58,120 | -Os |
| AI families | cult 4, garg 3, ghost 3, beast 4, boss 3, water 3, spid 2, small 2 (all 8: 24) | | -Os (game) |

`init` (boot only, never beside a map's closure; m8-headroom): 4 pages,
15,139 B at -O2 (was 2, 5,462): besides the pack mount, tables, tiles and
resources it holds the route's check (b64_route_open), the sound boot, the
message lines' setup, the front end's level table and episode check and
the trace's game checks, each run by its resident entry point
(engine/code/boot.h). A part must not call a resident entry point that
runs init itself (fatal: `code unit init run while a unit executes`).

## 2. What a map keeps (U) and what loads on top

- Single player: U = bake + the map's families (the game's closure, D18).
- Any local match: U = single player + split + mp. Measured on all 68 maps
  for co-op of 2, 3 and 4, co-op at skill 4 with monsters respawning,
  BloodBath of 2 (monsters 0 and 1) and of 4 (monsters 2) and teams of 4:
  the closure is the same in every match mode (BloodBath with monsters off
  still names the map's families).
- Online client: thin start, no families: U = net + bake + mp.

Largest U: Blood cart single player 20 (e2m5, e2m7, e2m9, e4m4), match 23;
PP/CP single player 24 (e6m5), match 27 (e6m5), 26 (cp09), 25 (e6m4), 24
(e6m6).

On top of U:

- the map start's transient units: mapload (6) before the game's start,
  gstart (7) before and after the game's closure; on a level change the
  previous map's closure is still loaded for mapload and gstart's first run;
- the front end while a map is loaded (engine/ui/ui.c): single player front
  + save (pause menu, save and load paths: the planner loads front again
  while a save is written); a match front only, or save alone during the
  settings swap (section 3); online front only (the join image's decode is
  a transient save).

Before this change the map start needed U + 7 with split and bake loaded
(e6m5 match 34) and the pause U + 9 (e6m5 single player 33, e6m6 match 33):
reachable fatals `code unit ... does not fit` and `pool code overflow`.

## 3. Rules

1. Step-aside (engine/code code_aside, engine/res/glue.c): from
   b64_game_map to the end of b64_game_map_start, units split and bake are
   unloaded; they are loaded again after the game's map start, and bake's
   map op (r_bake_map_unit) runs then. Nothing calls them in between: the
   host's code_call refuses an unloaded unit, and before unloading a unit
   the host scans resident data (image data and bss without the RDRAM
   model's rows, plus the game state row) for any word pointing into the
   unit's code or read-only data (sections b64u_split and b64u_bake of the
   host build), fatal when one does; the dispatch table is the one allowed
   reference (D18's exception is for the AI families only). Its selftest
   plants a pointer into unit test and must be refused. The map start
   peak is then the game's closure + 7 (at most 8 families + mp = 25 + 7).
2. Units front and save are built for size (-Os): 4 and 3 pages.
3. A match's menus load front only; leaving a SETTINGS page with a change in a
   match writes the settings record at once by the settings swap: front
   unloaded, save loaded, the record pumped over the next frames (the paused
   view drawn without the menu, pads ignored), save unloaded, front loaded
   again (`ui: settings swap us=... out_in_us=... write_us=... back_us=...`).
4. The map start's guard (code_map_log): the frames the front end loads on
   top of the map (single player front + save, a match or online the
   larger of front and save) must fit beside U, else fatal at the map start
   (`code: map NAME keeps U frames and its pause needs K more`). The start
   line logs it: `code: map NAME start used=U peak=P of 32 pause=K`.
5. The game's closure keeps ENG_CODE_FRAMES_FREE (8) frames free, as
   before; with split and bake aside it counts only the closure and the
   units still loaded.

Worst with the rules: single player e6m5 24 + 7 = 31, match e6m5 27 + 4 =
31, map start e6m5 match 29; online start 27 (net 14 + front 4 + mp 2 +
gstart 7; net was 15 pages before the milestone-1 link scene's removal,
merge set 19), the join image's decode 26, the online menu 23.

## 4. The server

b64-server is a PC program and never runs on a cart: it boots its code
pool unbounded (code_unbounded, host only): units take no frames there and
no closure or transient unit meets the cart's frame limits (a custom map
naming all 8 families needs mp + 24 + gstart 7 = 32 with 8 kept free on a
cart). N64 clients of such a map are not affected: they start it thin, and
the server's own fit proof (tools/cook/n64_custom.py) marks maps too large
for the cart PC ONLY.

## 5. The proof

`tools/cook/codefit.py` (`make codefit`, run by test/run/ship.sh and
tools/build.py after every cart ROM): every map of the ROM's pack started
on the same build's host (`b64-host --cart ROM`, a 3-tick play scene) in
single player and in a co-op match of 4, its start line read and the
engine's own guard (rule 4) in force; the online client's rows from the
unit pages (`b64-host --units`); then the negative control on the map with
the largest need: its rows with the slack planted in the pool
(`b64-host --plant-frames N`) fit, with one frame more they fail. The
game's own save unit (`game_decl_t.save_unit`, architecture.md 6; Shadow
Warrior's `gsave`, none for Blood) comes from the same declaration
(`b64-host --units` prints `code: game save unit NAME`): a single
player's pause need is save + the larger of front and that unit, in the
engine's guard (`engine/res/glue.c` pause_need) and counted again from
the unit pages here (a start line below the count fails). It never loads
in a match or online (eng_code_run refuses it while split or net is
loaded, fatal), so those rows do not count it. Its control, on the same
map: the unit counted as the pages that fill the pool (`b64-host
--plant-save-unit P`) fits, one page more fails. The custom-map proof
(n64_custom.py fit) adds the online rows. The settings
swap's gate: test/run/settings-swap.sh (host, and `--ares`).
