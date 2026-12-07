# SPDX-License-Identifier: GPL-2.0-only
# Derived from Duke Nukem 3D src at 55c5f95 (the file list of the game port); see game/duke/LICENSE.
#
# game/duke: the Duke Nukem 3D simulation (PORT.md). Bring-up stage: built
# through its own targets:
#   duke-con   make duke-con OUT=DIR [DUKE_GRP=FILE]: the game's CON compiler
#              (tool/con.c) on the GRP's GAME.CON, DEFS.CON, USER.CON:
#              DIR/con.bin (the compiled image, duke-cook.md 4),
#              DIR/con-names.txt (the sound, song and map files it names) and
#              DIR/con-sounds.txt (the sound table: number, file, pitch
#              start and end, priority, flags)
#   duke-host  the headless host harness (game + engine/world + test/*.c)
#   duke-run   start DUKE_MAP from the player's DUKE3D.GRP and run
#              DUKE_TICKS ticks with zero input, the state hash every 40
#   duke-trace the oracle's sets (duke-oracle-fixtures.md): every tick's
#              three hashes equal the oracle's, then the negative control
#   duke-view  the view's checks (test/viewcheck.c, docs/specs/duke-view.md)
#   duke-save  the save proof (test/saves.c, docs/specs/duke-save.md 7.2)
DUKE_SOURCES := $(sort $(wildcard game/duke/*.c))
DUKE_TEST_SOURCES := $(sort $(wildcard game/duke/test/*.c))
DUKE_DATA ?= $(B64_WORK)/data/duke
DUKE_GRP ?= $(DUKE_DATA)/DUKE3D.GRP
DUKE_MAP ?= e1l1
DUKE_TICKS ?= 600
DUKE_FIXTURES ?= $(B64_WORK)/fixtures/duke
DUKE_HOST_DIR := $(BUILD_DIR)/duke-host
# The oracle's build settings the port mirrors (duke-oracle-fixtures.md 1,
# 12): plain char unsigned, no strict aliasing, 32-bit signed overflow
# wraps. The original's sources are compiled with warnings off for now
# (PORT.md 4); an implicit declaration stays an error.
DUKE_CFLAGS := -funsigned-char -fno-strict-aliasing -fwrapv -w -Werror=implicit-function-declaration \
 -Igame/duke -Igame/duke/compat
ifeq ($(B64_GAME),duke)
B64_SOURCES += $(DUKE_SOURCES)
B64_CODE_UNIT_FRAGMENTS += game/duke/units.def
# The game's cart code is optimised for size, as Blood's and Shadow
# Warrior's; int* meets int32_t* (long on the cart) where the original
# assumed one type: -fpermissive (PORT.md 4).
$(BUILD_DIR)/cart/game/duke/%.o: N64_CFLAGS += -Os -std=gnu99 $(DUKE_CFLAGS) -fpermissive
$(BUILD_DIR)/host/game/duke/%.o: COMMON += -std=gnu99 $(DUKE_CFLAGS)
endif
DUKE_HOST_OBJECTS := $(addprefix $(DUKE_HOST_DIR)/,$(DUKE_SOURCES:.c=.o))
DUKE_HARNESS_OBJECTS := $(addprefix $(DUKE_HOST_DIR)/,$(DUKE_TEST_SOURCES:.c=.o) engine/world/test/support.o \
 engine/world/test/host.o $(WORLD_SOURCES:.c=.o) engine/save/save_codec.o engine/save/save_free.o)
.PHONY: duke-objs duke-host duke-run duke-con duke-trace duke-fight duke-view duke-save duke-share
# The harness build instruments the game files: the code-unit guard
# (test/guard.c) sees each entry into a unit's section (dukeunit.h).
$(DUKE_HOST_DIR)/game/duke/%.o: game/duke/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=gnu99 -O2 -g $(COMMON) $(DUKE_CFLAGS) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 \
	 $(if $(filter game/duke/test/%,$<),,-finstrument-functions) -MMD -MP -c $< -o $@
$(DUKE_HOST_DIR)/engine/%.o: engine/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -MMD -MP -c $< -o $@
duke-objs: $(DUKE_HOST_OBJECTS)
$(DUKE_HOST_DIR)/duke-host: $(DUKE_HOST_OBJECTS) $(DUKE_HARNESS_OBJECTS)
	$(HOST_CC) -m32 -o $@ $^ -lm
duke-host: $(DUKE_HOST_DIR)/duke-host

# The CON tool: the game's compiler (gamedef.c's DUKE_CON_COMPILER part),
# the globals it fills and the image writer, nothing of the run time.
DUKE_CON_TOOL := $(BUILD_DIR)/duke-con/duke-con
DUKE_CON_DIR := $(BUILD_DIR)/duke-con/out
$(DUKE_CON_TOOL): game/duke/tool/con.c game/duke/gamedef.c game/duke/global.c game/duke/dukecon.c \
 game/duke/dukeutil.c $(wildcard game/duke/*.h game/duke/compat/*.h) | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=gnu99 -O2 $(COMMON) $(DUKE_CFLAGS) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 \
	 -DDUKE_CON_COMPILER -DDUKE_CON_TOOL -o $@ game/duke/tool/con.c game/duke/gamedef.c game/duke/global.c \
	 game/duke/dukecon.c game/duke/dukeutil.c
$(DUKE_CON_DIR)/con.bin: $(DUKE_CON_TOOL) $(DUKE_GRP)
	@mkdir -p $(dir $@)
	$(DUKE_CON_TOOL) $(DUKE_GRP) $(DUKE_CON_DIR)
duke-con: $(DUKE_CON_TOOL)
	@[ -n "$(OUT)" ] || { echo "duke-con: give OUT=DIR"; exit 1; }
	@mkdir -p $(OUT)
	$< $(DUKE_GRP) $(OUT)

DUKE_HOST = $(DUKE_HOST_DIR)/duke-host --data $(DUKE_DATA) --con $(DUKE_CON_DIR)/con.bin
duke-run: $(DUKE_HOST_DIR)/duke-host $(DUKE_CON_DIR)/con.bin
	$(DUKE_HOST) --map '$(DUKE_MAP)' --ticks $(DUKE_TICKS)
# Run with DUKE_DATA pointing at the original v1.3d shareware GRP.
duke-share: $(DUKE_HOST_DIR)/duke-host $(DUKE_CON_DIR)/con.bin
	@set -e; for n in 1 2 3 4 5 6; do \
	 $(DUKE_HOST) --shareware --share-check --map e1l$$n --ticks 180 --every 0; \
	done
	@out=$$($(DUKE_HOST) --ticks 0 2>&1); code=$$?; \
	 test $$code -ne 0 && printf '%s\n' "$$out" | grep 'CON conversion 13 does not match edition 0'
# The sprite pool's combat peak (test/fight.c; duke-sim.md 5.2): E4L11 (the
# most map sprites) and E2L5, 6,000 ticks at the hardest skill.
duke-fight: $(DUKE_HOST_DIR)/duke-host $(DUKE_CON_DIR)/con.bin
	$(DUKE_HOST) --map e4l11 --skill 4 --fight --ticks 6000 --every 0
	$(DUKE_HOST) --map e2l5 --skill 4 --fight --ticks 6000 --every 0

# The oracle's sets (duke-oracle-fixtures.md 2): the packets replayed, every
# record's state, world and game hashes equal (e1l1, e1l2, e2l1, the
# two-player dukematch dm on E2L11, and long: E1L1 for 10,000 ticks with the
# map restarted after each death); then the negative controls (e1l1's and
# dm's packets one tick late from tick 20: must be caught).
DUKE_SET = --map $(1) --input $(DUKE_FIXTURES)/input/$(1)-p0.txt --hashes $(DUKE_FIXTURES)/trace/$(1)/play.hashes \
 --trace $(DUKE_FIXTURES)/trace/$(1)/play.trace
DUKE_DM = --map e2l11 --input $(DUKE_FIXTURES)/input/dm-p0.txt --input $(DUKE_FIXTURES)/input/dm-p1.txt \
 --hashes $(DUKE_FIXTURES)/trace/dm/play.hashes --trace $(DUKE_FIXTURES)/trace/dm/play.trace
duke-trace: $(DUKE_HOST_DIR)/duke-host $(DUKE_CON_DIR)/con.bin
	$(DUKE_HOST) $(call DUKE_SET,e1l1)
	$(DUKE_HOST) $(call DUKE_SET,e1l2)
	$(DUKE_HOST) $(call DUKE_SET,e2l1)
	$(DUKE_HOST) $(DUKE_DM)
	$(DUKE_HOST) --map e1l1 --restart --input $(DUKE_FIXTURES)/input/long-p0.txt \
	 --hashes $(DUKE_FIXTURES)/trace/long/play.hashes
	! $(DUKE_HOST) $(call DUKE_SET,e1l1) --negative
	! $(DUKE_HOST) $(DUKE_DM) --negative
	@out=$$($(DUKE_HOST) --map e1l1 --guard-check 2>&1); code=$$?; \
	 if [ $$code -eq 4 ] && echo "$$out" | grep -q 'code unit gstart entered while not loaded'; \
	 then echo "code unit guard negative control: caught"; else echo "$$out" | tail -3; \
	 echo "code unit guard negative control: NOT CAUGHT (exit $$code)"; exit 1; fi

# The view (test/viewcheck.c, duke-view.md): the camera records of the
# picture fixtures (pose/<set>/*.pose at ticks 0, 300, 600, each drawn 16
# times at its tick as the oracle's jobs, no frame drawn between) and the
# view records of pic/e1l1 and pic/e2l1 at tick 0 (mirrors, the mirror
# chosen, sky, visibility); the oracle's sets replayed with every player's
# view drawn after every tick (every record's hashes equal, the state
# unchanged by each frame); then the negative controls: views that write
# the player's visibility, an actor record's displayed picture or a
# sector's panning, a camera moved by one unit, and a view drawn with the
# map's closure empty (the code unit view not loaded: the guard stops it).
DUKE_CAUGHT = out=$$($(1) 2>&1); code=$$?; if [ $$code -ne 0 ] && echo "$$out" | grep -q '$(2)'; \
 then echo "duke-view negative control ($(3)): caught"; else echo "$$out" | tail -3; \
 echo "duke-view negative control ($(3)): NOT CAUGHT (exit $$code)"; exit 1; fi
duke-view: $(DUKE_HOST_DIR)/duke-host $(DUKE_CON_DIR)/con.bin
	$(DUKE_HOST) $(call DUKE_SET,e1l1) --pic $(DUKE_FIXTURES)/pose/e1l1 \
	 --view-record $(DUKE_FIXTURES)/pic/e1l1/start.view
	$(DUKE_HOST) $(call DUKE_SET,e1l2) --pic $(DUKE_FIXTURES)/pose/e1l2
	$(DUKE_HOST) $(call DUKE_SET,e2l1) --pic $(DUKE_FIXTURES)/pose/e2l1 \
	 --view-record $(DUKE_FIXTURES)/pic/e2l1/start.view
	$(DUKE_HOST) $(DUKE_DM) --pic $(DUKE_FIXTURES)/pose/dm
	$(DUKE_HOST) $(call DUKE_SET,e1l1) --view
	$(DUKE_HOST) $(call DUKE_SET,e1l2) --view
	$(DUKE_HOST) $(call DUKE_SET,e2l1) --view
	$(DUKE_HOST) $(DUKE_DM) --view
	$(DUKE_HOST) --map e1l1 --restart --input $(DUKE_FIXTURES)/input/long-p0.txt \
	 --hashes $(DUKE_FIXTURES)/trace/long/play.hashes --view
	@$(call DUKE_CAUGHT,$(DUKE_HOST) $(call DUKE_SET,e1l1) --view-poison 1,the drawn views changed the state,visibility)
	@$(call DUKE_CAUGHT,$(DUKE_HOST) $(call DUKE_SET,e1l1) --view-poison 2,the drawn views changed the state,displayed picture)
	@$(call DUKE_CAUGHT,$(DUKE_HOST) $(call DUKE_SET,e1l1) --view-poison 3,the drawn views changed the state,panning)
	@$(call DUKE_CAUGHT,$(DUKE_HOST) $(call DUKE_SET,e1l1) --pic $(DUKE_FIXTURES)/pose/e1l1 --pic-shift 1,MISMATCH,camera moved)
	@$(call DUKE_CAUGHT,$(DUKE_HOST) $(call DUKE_SET,e1l1) --view --drop-closure,code unit view entered while not loaded,closure dropped)

# Saves (test/saves.c, duke-save.md 7.2): the save fixtures' sets with a
# save and load at every point through the engine's path (base rebuilt and
# equal to the first map start's, free records cleared, coded, loaded),
# every later tick's hashes equal to the uninterrupted run's (the long sets
# with the god switch on after the base). Then the negative controls of
# 7.2.3, each caught at its tick: the reference's every-other-tick reset
# (e1l1 at 302), its animated-wall rewrite (e2l1 at 301, the first tick
# compared after the load), Blood's keep ranges for free slots (e2l1 at 301).
DUKE_SAVE_FIX = $(DUKE_FIXTURES)/save
DUKE_SAVE_SHORT = --map $(1) --input $(DUKE_FIXTURES)/input/$(1)-p0.txt --hashes $(DUKE_SAVE_FIX)/trace/$(1)/cont.hashes
DUKE_SAVE_LONG = --map $(1) --god --input $(DUKE_SAVE_FIX)/input/$(1)-p0.txt \
 --hashes $(DUKE_SAVE_FIX)/trace/$(1)/cont.hashes --save-at 1500,1501,3000,4500,6000,7500,9000
DUKE_SAVE_CAUGHT = out=$$($(1) 2>&1); code=$$?; if [ $$code -ne 0 ] && echo "$$out" | grep -q '$(2)'; \
 then echo "duke-save negative control ($(3)): caught"; else echo "$$out" | tail -3; \
 echo "duke-save negative control ($(3)): NOT CAUGHT (exit $$code)"; exit 1; fi
duke-save: $(DUKE_HOST_DIR)/duke-host $(DUKE_CON_DIR)/con.bin
	$(DUKE_HOST) $(call DUKE_SAVE_SHORT,e1l1) --save-at 300,301
	$(DUKE_HOST) $(call DUKE_SAVE_SHORT,e1l2) --save-at 300
	$(DUKE_HOST) $(call DUKE_SAVE_SHORT,e2l1) --save-at 300
	$(DUKE_HOST) $(call DUKE_SAVE_LONG,e2l8)
	$(DUKE_HOST) $(call DUKE_SAVE_LONG,e4l11)
	$(DUKE_HOST) $(call DUKE_SAVE_LONG,e1l4)
	@$(call DUKE_SAVE_CAUGHT,$(DUKE_HOST) $(call DUKE_SAVE_SHORT,e1l1) --save-at 301 --save-neg phase,tick 302 differs,every-other-tick reset)
	@$(call DUKE_SAVE_CAUGHT,$(DUKE_HOST) $(call DUKE_SAVE_SHORT,e2l1) --save-at 300 --save-neg walls,tick 301 differs,wall rewrite)
	@$(call DUKE_SAVE_CAUGHT,$(DUKE_HOST) $(call DUKE_SAVE_SHORT,e2l1) --save-at 300 --save-neg free,tick 301 differs,Blood's keep ranges)
-include $(DUKE_HOST_OBJECTS:.o=.d) $(DUKE_HARNESS_OBJECTS:.o=.d)
