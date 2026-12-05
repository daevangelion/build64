# SPDX-License-Identifier: GPL-2.0-only
# Derived from NBlood source/blood/src at 497385d6 (the file list of the game port); see game/blood/LICENSE.
#
# game/blood: the Blood simulation (PORT.md). Part of the engine build
# (host and cart) when B64_GAME=blood (the trace scene names its game);
# otherwise it builds through its own targets:
#   blood-objs       every game/blood/*.c for the host (-m32), project flags
#   blood-cart-objs  the same for the cart (big-endian MIPS)
#   blood-host       the host trace harness (game + engine/world + test/)
#   blood-trace      run the harness on the E1M1 oracle traces, then its
#                    negative control (input one tick late: must be caught)
#                    and the save/load round trip at tick 300, the limits,
#                    the level flow (--exit: every level of BLOOD.INI and
#                    CRYPTIC.INI from the game's level tables, its start and
#                    both exits: next level with the player carried, or the
#                    episode's end; a negative control), game over and
#                    restart (--restart); the view (--view: game_view's palette,
#                    tint and tilt, the weapon layer, the HUD, the choking
#                    hand and the messages in scripted situations, with
#                    negative controls); then the save stream (--save-dump: the
#                    sink's pieces are game_save's bytes, the fixed part at
#                    the same offsets at ticks 0, 300 and 600 of E1M1's act
#                    run and CP09's first session, game_save_tables' records
#                    the stream's and the live state's, and the stream with
#                    its free records zeroed loads to the same state hash;
#                    --new-game: game_new and
#                    map start give the same stream on a fresh boot, after
#                    a played game and after a level end with a carried
#                    player), written to $(BUILD_DIR)/blood-host/saves;
#                    then --reset: every map of both level lists played at
#                    every skill, then a new game's E1M1 equal to a boot's
#                    (map-start stream byte for byte, hash at map start and
#                    60 ticks on), a save in E1M1 loaded after a CP01 game,
#                    and a negative control (a hit record kept over
#                    game_new: must be caught); then --skill: the menu's
#                    skill on every path (new game, the front end's save,
#                    a load after a game at another skill, the next level)
#                    in the options, the profile, the player's and an
#                    enemy's damage tables and one known hit, at every
#                    skill, and a negative control (the player's table the
#                    enemies': must be caught); then --hostile: crafted bad
#                    maps (CUSTOMMAPS.md 3, 4), one record past a limit
#                    each: refused through the fatal path with the check's
#                    own message, or (a full event queue or sequence table,
#                    a message, gib list or start zone past its table) the
#                    excess dropped and play going on
#   blood-long       the oracle's 12 long play sessions (4 maps x 3, 9,000
#                    ticks) against their per-tick hashes and key records;
#                    one summary line each, the details in
#                    $(BUILD_DIR)/blood-host/long/<map>-s<n>.txt; then its
#                    negative control (E1M6 s1 input one tick late: must be
#                    caught)
#   blood-camp       the oracle's campaign runs (every map with an
#                    input/camp-MAP.txt, 3,000 ticks, the long sessions'
#                    settings) the same way, one summary line each; the
#                    port's game_state_hash per tick in
#                    $(BUILD_DIR)/blood-host/camp/<map>.hashes; at ticks
#                    600, 1200, 1800 and 2400 (the spec's points,
#                    build-world.md "Free slots and saved games") the save's
#                    tables against its stream, and the stream with its free
#                    records zeroed loaded and played on to the next point
#                    (or the end) must give the run's state hash; then its
#                    negative control (E1M7 with a live sprite's velocities
#                    overwritten in the zeroed stream: must be caught)
#   blood-mp         M7 local matches (D23): the oracle's multiplayer
#                    sessions (fixtures/mp, manifest/mp.json: co-op,
#                    BloodBath and teams, 2-4 players, 3,000 ticks) against
#                    their per-tick hashes and key records (every player's
#                    fields; the scripted-damage <map>-dm4-burst sets, with
#                    an events.txt, are skipped: no harness mode yet), one
#                    summary line each, details in
#                    $(BUILD_DIR)/blood-host/mp/<session>.txt; the negative
#                    control (bb1-dm4, the last player's input one tick
#                    late: must be caught); then --mp-rules (set-up, one pad
#                    per player, views and 2D in every layout, messages,
#                    saves refused, frag and time limits, gib recycling)
#   blood-unitcheck  the game's transient code units (gameunit.h) on the
#                    linked cart ELF of `make rom` (page budgets, no
#                    reference into them but the engine's dispatch, none
#                    between units) and its negative control
#   blood-bots       server bots (BOTS.md), on every BloodBath map:
#                    game_bot_probe's proof at the server's map start (no
#                    other player's body blocks, nor the ones slots left;
#                    then 10,000 random probes each: world state hash,
#                    generators, events and sound requests unchanged, the
#                    same probe twice equal, the movement without the
#                    restore caught); the movers (--bot-movers: doors,
#                    lifts, slides and rotating doors to both end states
#                    and back, one at a time and all at once, the hash
#                    kept, one of each left set caught, each slide's and
#                    rotating door's end against the game's own run of it;
#                    teleport destinations); swimming
#                    (--bot-swim: JUMP up, CROUCH down, out at a surface,
#                    in from one); the
#                    rest of the interface (--bot-api: spawns, items taken
#                    and respawned, self, the brain's goals all plannable,
#                    inventory wanted, a death and respawn, the calls
#                    leaving the state hash);
#                    summary lines, details in $(BUILD_DIR)/blood-host/bots/
BLOOD_SOURCES := $(sort $(wildcard game/blood/*.c))
# Server bots (docs/specs/blood-bots.md): the host objects only (b64-server,
# b64-host, the harness); never the cart or the PC client, whose links then
# fail on any reference into them.
BLOOD_SERVER_SOURCES := game/blood/bot.c game/blood/botbrain.c
BLOOD_SHARED_SOURCES := $(filter-out $(BLOOD_SERVER_SOURCES),$(BLOOD_SOURCES))
# The oracle's build settings (docs/specs/oracle-fixtures.md 1.1) the game
# mirrors on every target: plain char unsigned (e4m3: sector 56's filler 128
# names its wall 386+128, as unsigned; signed it would be 386-128, a wall of
# another sector, and AlignSlopes would tilt the sector from tick 1), no
# strict aliasing; and 32-bit signed overflow wraps alike on x86 and MIPS.
# Engine code keeps the project's flags.
BLOOD_CFLAGS := -funsigned-char -fno-strict-aliasing -fwrapv
ifeq ($(B64_GAME),blood)
B64_SOURCES += $(BLOOD_SHARED_SOURCES)
B64_HOST_SOURCES += $(BLOOD_SERVER_SOURCES)
B64_PC_REPLACES += $(BLOOD_SERVER_SOURCES)
B64_CODE_UNIT_FRAGMENTS += game/blood/units.def
# The game's cart code is optimised for size (all game objects: -O2 465,857
# bytes of text and read-only data, -Os 338,053): the resident image row is
# 672 KiB. Except the files the heavy tick spends its game time in (E4M5
# ticks 300-440 of its campaign input, on the cart): -O2 there costs 8,192
# bytes of image and saves 1.5 ms of the 29.6 ms tick. The enemy families
# (code units) gain nothing at -O2 on that tick and would take 6 more pages.
$(BUILD_DIR)/cart/game/blood/%.o: N64_CFLAGS += -Os $(BLOOD_CFLAGS)
BLOOD_CART_O2 := fx asound eventq seq actormove
$(foreach f,$(BLOOD_CART_O2),$(eval $(BUILD_DIR)/cart/game/blood/$(f).o: N64_CFLAGS += -O2))
# A test build's failed dassert traps where it stands (common_game.h): the
# trap's address gives its file and line. Tail merging would let a
# function's checks share one trap, all with the first one's line (seq.o:
# 27 of 38 traps on line 322); without it each keeps its own, at no cost in
# size.
ifeq ($(B64_TEST),1)
$(BUILD_DIR)/cart/game/blood/%.o: N64_CFLAGS += -fno-tree-tail-merge
endif
$(BUILD_DIR)/host/game/blood/%.o: COMMON += $(BLOOD_CFLAGS)
endif
BLOOD_TEST_SOURCES := $(sort $(wildcard game/blood/test/*.c))
# engine/in/in.c: the pad's mapping to game input, for play routes (test/route.c).
BLOOD_WORLD_TEST := engine/world/test/support.c engine/world/test/host.c engine/world/test/art.c engine/in/in.c
BLOOD_FIXTURES ?= $(B64_WORK)/fixtures
BLOOD_DATA ?= $(B64_WORK)/data/blood
BLOOD_TRACES ?= walk move act
BLOOD_HOST_DIR := $(BUILD_DIR)/blood-host
BLOOD_CART_DIR := $(BUILD_DIR)/blood-cart
BLOOD_HOST_OBJECTS := $(addprefix $(BLOOD_HOST_DIR)/,$(BLOOD_SOURCES:.c=.o))
BLOOD_HARNESS_OBJECTS := $(addprefix $(BLOOD_HOST_DIR)/,$(BLOOD_TEST_SOURCES:.c=.o) $(BLOOD_WORLD_TEST:.c=.o) $(WORLD_SOURCES:.c=.o))
BLOOD_CART_OBJECTS := $(addprefix $(BLOOD_CART_DIR)/,$(BLOOD_SHARED_SOURCES:.c=.o))
# The enemy families (code units, aiunit.h). In the harness build each is
# instrumented and its code moved to section aifam_<family> for the unit
# guard (test/guard.c).
BLOOD_FAMILIES := bat beast boneel burn caleb cerber cult garg ghost gilbst hand hound innoc pod rat spid tchern zomba zombf
BLOOD_FAMILY_HOST_OBJECTS := $(foreach f,$(BLOOD_FAMILIES),$(BLOOD_HOST_DIR)/game/blood/ai$(f).o)
# The match unit (units.def `mp`) likewise, in section unit_mp.
BLOOD_MP_HOST_OBJECT := $(BLOOD_HOST_DIR)/game/blood/viewmp.o $(BLOOD_HOST_DIR)/game/blood/droppack.o
# The transient units (gameunit.h): UNIT_CODE names each unit's section
# unit_<unit>; every game file is instrumented so that the guard sees each
# entry into one.
$(BLOOD_HOST_OBJECTS): COMMON += -finstrument-functions
.PHONY: blood-objs blood-cart-objs blood-host blood-trace blood-units blood-long blood-camp blood-mp blood-droppack
$(BLOOD_HOST_DIR)/game/blood/%.o: COMMON += $(BLOOD_CFLAGS)
$(BLOOD_CART_DIR)/game/blood/%.o: N64_CFLAGS += $(BLOOD_CFLAGS)
$(BLOOD_HOST_DIR)/%.o: %.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -Igame/blood -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -MMD -MP -c $< -o $@
$(BLOOD_FAMILY_HOST_OBJECTS): $(BLOOD_HOST_DIR)/game/blood/ai%.o: game/blood/ai%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -Igame/blood -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 \
	 -finstrument-functions -fno-reorder-functions -MMD -MP -c $< -o $@
	objcopy --rename-section .text=aifam_$*,alloc,load,readonly,code,contents $@
$(BLOOD_MP_HOST_OBJECT): $(BLOOD_HOST_DIR)/game/blood/%.o: game/blood/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -Igame/blood -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 \
	 -finstrument-functions -fno-reorder-functions -MMD -MP -c $< -o $@
	objcopy --rename-section .text=unit_mp,alloc,load,readonly,code,contents $@
$(BLOOD_CART_DIR)/%.o: %.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(N64_CC) $(N64_CFLAGS) -Igame/blood -MMD -MP -c $< -o $@
blood-objs: $(BLOOD_HOST_OBJECTS)
blood-cart-objs: $(BLOOD_CART_OBJECTS)
$(BLOOD_HOST_DIR)/blood-trace: $(BLOOD_HOST_OBJECTS) $(BLOOD_HARNESS_OBJECTS)
	$(HOST_CC) -m32 -o $@ $^ -lm
blood-host: $(BLOOD_HOST_DIR)/blood-trace
blood-trace: $(BLOOD_HOST_DIR)/blood-trace
	$< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) $(BLOOD_TRACES)
	$< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --negative $(BLOOD_TRACES)
	$< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --save 300 $(BLOOD_TRACES)
	$< --data $(BLOOD_DATA) --pool 600 --limits
	$< --data $(BLOOD_DATA) --exit
	$< --data $(BLOOD_DATA) --restart
	$< --data $(BLOOD_DATA) --view
	@mkdir -p $(BLOOD_HOST_DIR)/saves
	$< --data $(BLOOD_DATA) --map E1M1 --ticks 600 --play $(BLOOD_FIXTURES)/input/e1m1-act.txt --save-dump 300,600 $(BLOOD_HOST_DIR)/saves
	$< --data $(BLOOD_DATA) --map CP09 --ticks 600 --play $(BLOOD_FIXTURES)/input/play-cp09-s1.txt --save-dump 300,600 $(BLOOD_HOST_DIR)/saves
	$< --data $(BLOOD_DATA) --new-game $(BLOOD_HOST_DIR)/saves
	$< --data $(BLOOD_DATA) --reset
	$< --data $(BLOOD_DATA) --skill
	$< --data $(BLOOD_DATA) --hostile
# D18: the families each of the 69 maps can need (every map must start),
# then the oracle's 12 play sessions and the three E1M1 inputs with the
# unit guard on, then the negative control: a family the E1M6 session runs
# taken out of its closure must stop the run naming its unit. Then the
# transient units' negative controls (gameunit.h): each of ginit, gstart and
# gsave run without being loaded (--drop-unit) must stop an E1M1 run with a
# save in the guard, naming the unit.
BLOOD_PLAY := cp09 e1m6 e2m5 e3m1
BLOOD_GAME_UNITS := ginit gstart gsave
blood-units: $(BLOOD_HOST_DIR)/blood-trace
	$< --data $(BLOOD_DATA) --units
	set -e; for m in $(BLOOD_PLAY); do for s in 1 2 3; do \
	 $< --data $(BLOOD_DATA) --map $$(echo $$m | tr a-z A-Z) --play $(BLOOD_FIXTURES)/input/play-$$m-s$$s.txt; done; done
	set -e; for r in $(BLOOD_TRACES); do \
	 $< --data $(BLOOD_DATA) --map E1M1 --ticks 600 --play $(BLOOD_FIXTURES)/input/e1m1-$$r.txt; done
	@out=$$($< --data $(BLOOD_DATA) --map E1M6 --drop garg --play $(BLOOD_FIXTURES)/input/play-e1m6-s1.txt 2>&1); code=$$?; \
	 echo "$$out" | tail -1; \
	 if [ $$code -eq 4 ] && echo "$$out" | grep -q "code unit ai_garg not loaded"; then echo "units negative control: PASS"; \
	 else echo "units negative control: FAIL (exit $$code)"; exit 1; fi
	@mkdir -p $(BLOOD_HOST_DIR)/units
	@for u in $(BLOOD_GAME_UNITS); do \
	 out=$$($< --data $(BLOOD_DATA) --drop-unit $$u --map E1M1 --ticks 60 --play $(BLOOD_FIXTURES)/input/e1m1-act.txt \
	  --save-dump 30 $(BLOOD_HOST_DIR)/units 2>&1); code=$$?; echo "$$out" | tail -1; \
	 if [ $$code -eq 4 ] && echo "$$out" | grep -q "code unit $$u not loaded"; then echo "unit $$u negative control: PASS"; \
	 else echo "unit $$u negative control: FAIL (exit $$code)"; exit 1; fi; done
# The transient units on the linked cart ELF (test/unitcheck.py: page
# budgets, no reference into them but the engine's dispatch table, none
# between units), after `make rom B64_GAME=blood`; then its negative control
# (a family unit checked as transient must fail on the AI state tables).
.PHONY: blood-unitcheck
blood-unitcheck:
	$(PYTHON) game/blood/test/unitcheck.py $(ELF)
	@if $(PYTHON) game/blood/test/unitcheck.py --control $(ELF) > $(BUILD_DIR)/unitcheck-control.txt; \
	 then echo "unitcheck negative control: FAIL (passed)"; exit 1; \
	 else echo "unitcheck negative control: PASS ($$(grep -c 'refers to ai_garg' $(BUILD_DIR)/unitcheck-control.txt) resident references into ai_garg)"; fi
blood-long: $(BLOOD_HOST_DIR)/blood-trace
	@mkdir -p $(BLOOD_HOST_DIR)/long
	@fail=0; for m in $(BLOOD_PLAY); do for s in 1 2 3; do \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --long $$m $$s > $(BLOOD_HOST_DIR)/long/$$m-s$$s.txt 2>&1; \
	 code=$$?; tail -1 $(BLOOD_HOST_DIR)/long/$$m-s$$s.txt; [ $$code -eq 0 ] || fail=1; done; done; \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --negative --long e1m6 1 > $(BLOOD_HOST_DIR)/long/negative.txt 2>&1; \
	 code=$$?; tail -1 $(BLOOD_HOST_DIR)/long/negative.txt; \
	 if [ $$code -eq 1 ]; then echo "long negative control: PASS (the delayed input was caught)"; \
	 else echo "long negative control: FAIL (exit $$code)"; fail=1; fi; exit $$fail
# The oracle's campaign runs (fixtures input/camp-MAP.txt, trace/MAP/camp.*;
# the long sessions' settings, 3,000 ticks) on every map that has one: one
# summary line each, the port's game_state_hash per tick in camp/MAP.hashes
# (the engine trace's lines, for test/run/trace-compare.py).
blood-camp: $(BLOOD_HOST_DIR)/blood-trace
	@mkdir -p $(BLOOD_HOST_DIR)/camp
	@fail=0; for f in $(BLOOD_FIXTURES)/input/camp-*.txt; do m=$$(basename $$f .txt); m=$${m#camp-}; \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --camp $$m --game-hashes $(BLOOD_HOST_DIR)/camp/$$m.hashes \
	  --save-tables 600,1200,1800,2400 > $(BLOOD_HOST_DIR)/camp/$$m.txt 2>&1; code=$$?; tail -1 $(BLOOD_HOST_DIR)/camp/$$m.txt; \
	 [ $$code -eq 0 ] || { grep -h "FAIL\|differ:" $(BLOOD_HOST_DIR)/camp/$$m.txt | head -3; fail=1; }; done; \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --camp e1m7 --save-tables 1800 --zero-live \
	  > $(BLOOD_HOST_DIR)/camp/negative.txt 2>&1; code=$$?; \
	 if [ $$code -eq 1 ] && grep -q "save tables checked at 1 ticks, 1 failed" $(BLOOD_HOST_DIR)/camp/negative.txt; \
	 then echo "camp save tables negative control: PASS (the overwritten live record was caught)"; \
	 else echo "camp save tables negative control: FAIL (exit $$code)"; fail=1; fi; exit $$fail
blood-mp: $(BLOOD_HOST_DIR)/blood-trace
	@mkdir -p $(BLOOD_HOST_DIR)/mp
	@fail=0; for d in $(BLOOD_FIXTURES)/mp/*/mp.hashes; do s=$$(basename $$(dirname $$d)); \
	 [ -e $(BLOOD_FIXTURES)/mp/$$s/events.txt ] && continue; \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --mp-session $$s > $(BLOOD_HOST_DIR)/mp/$$s.txt 2>&1; \
	 code=$$?; tail -1 $(BLOOD_HOST_DIR)/mp/$$s.txt; [ $$code -eq 0 ] || fail=1; done; \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) --negative --mp-session bb1-dm4 > $(BLOOD_HOST_DIR)/mp/negative.txt 2>&1; \
	 code=$$?; tail -1 $(BLOOD_HOST_DIR)/mp/negative.txt; \
	 if [ $$code -eq 1 ]; then echo "mp negative control: PASS (the delayed input was caught)"; \
	 else echo "mp negative control: FAIL (exit $$code)"; fail=1; fi; exit $$fail
	$< --data $(BLOOD_DATA) --mp-rules
blood-droppack: $(BLOOD_HOST_DIR)/blood-trace
	$< --data $(BLOOD_DATA) --drop-packs
# D26 online play (NET.md 9): on E1M1's and CP09's campaign runs and BB1's
# 4-player match, the prediction through game_net_predict against the full
# tick and the prototype (--predict-api), every tick's record and extra
# round trips (--net-records), a thin client's view, sprites and 2D layer
# against the full game's every 250 ticks and N1 (--net-thin), and in the
# match slots emptied and filled (--net-slots); each run starts with a thin
# map start and the switch back to local play, both after the client's reset
# of the game state row, the thin start taking no more of the map row than
# local play's map start (--net-reset); at tick 100 a prediction past every
# link plane of the map on a thin client without the link marker sprites
# against the full game's, the link tables against the server's, a frame
# and a prediction with the body absent from the client's table
# (--net-links); records whose words are of different ticks (--net-mixed);
# in a match, game_net_player_alive's deaths and respawns and a thin client
# given each tick's global record agreeing with the server (--net-alive),
# and at tick 100 another player's body slot on a thin client holding an
# earlier occupant's content with the own body's record index, then the
# body, the own prediction unaffected (--net-bodies); one summary block
# each in $(BLOOD_HOST_DIR)/net/<session>.txt. A server cmdlog runs again
# with `blood-trace --data DIR --qw-cmdlog FILE` (its state hashes, and
# --net-bodies' clients wherever its bodies met such a slot).
BLOOD_NET_RUNS := --camp=e1m1 --camp=cp09 --mp-session=bb1-dm4 --mp-session=cpbb03-dm4
.PHONY: blood-net
blood-net: $(BLOOD_HOST_DIR)/blood-trace
	@mkdir -p $(BLOOD_HOST_DIR)/net
	@fail=0; for r in $(BLOOD_NET_RUNS); do o=$$(echo $$r | tr '=' ' '); n=$${r#*=}; \
	 $< --fixtures $(BLOOD_FIXTURES) --data $(BLOOD_DATA) $$o --predict-api --net-records --net-thin --net-slots --net-reset --net-links --net-mixed --net-alive --net-bodies \
	  > $(BLOOD_HOST_DIR)/net/$$n.txt 2>&1; code=$$?; \
	 grep -h "predict: [0-9]\|game_net_predict\|net records\|net thin\|N1:\|net slots\|net reset\|net links\|net mixed\|net alive\|net bodies\|bodies:\|sys_error\|equal$$" $(BLOOD_HOST_DIR)/net/$$n.txt; \
	 [ $$code -eq 0 ] || fail=1; done; exit $$fail
-include $(BLOOD_HOST_OBJECTS:.o=.d) $(BLOOD_HARNESS_OBJECTS:.o=.d) $(BLOOD_CART_OBJECTS:.o=.d)
BLOOD_BOT_MAPS := BB1 BB2 BB3 BB4 BB5 BB6 BB7 BB8 CPBB01 CPBB02 CPBB03 CPBB04
.PHONY: blood-bots
blood-bots: $(BLOOD_HOST_DIR)/blood-trace
	@mkdir -p $(BLOOD_HOST_DIR)/bots
	@fail=0; for m in $(BLOOD_BOT_MAPS); do \
	 $< --data $(BLOOD_DATA) --bot-probe $$m > $(BLOOD_HOST_DIR)/bots/$$m.txt 2>&1; code=$$?; \
	 grep -h "probes\|bodies:" $(BLOOD_HOST_DIR)/bots/$$m.txt; [ $$code -eq 0 ] || fail=1; \
	 $< --data $(BLOOD_DATA) --bot-movers $$m > $(BLOOD_HOST_DIR)/bots/$$m-movers.txt 2>&1; code=$$?; \
	 grep -h "mover_set" $(BLOOD_HOST_DIR)/bots/$$m-movers.txt; [ $$code -eq 0 ] || fail=1; \
	 $< --data $(BLOOD_DATA) --bot-swim $$m > $(BLOOD_HOST_DIR)/bots/$$m-swim.txt 2>&1; code=$$?; \
	 grep -h "bot swim" $(BLOOD_HOST_DIR)/bots/$$m-swim.txt; [ $$code -eq 0 ] || fail=1; \
	 $< --data $(BLOOD_DATA) --bot-api $$m > $(BLOOD_HOST_DIR)/bots/$$m-api.txt 2>&1; code=$$?; \
	 grep -h "inventory goal\|bot api" $(BLOOD_HOST_DIR)/bots/$$m-api.txt; [ $$code -eq 0 ] || fail=1; done; exit $$fail
