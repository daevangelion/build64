# SPDX-License-Identifier: GPL-2.0-only
# Derived from Shadow Warrior src at befcdd0 (the file list of the game port); see game/sw/LICENSE.
#
# game/sw: the Shadow Warrior simulation (PORT.md). Bring-up stage: not part
# of the engine build yet (no B64_GAME=sw); it builds through its own targets:
#   sw-objs   every game/sw/*.c for the host (-m32)
#   sw-host   the headless host harness (game + engine/world + test/host.c)
#   sw-run    start the first map ($bullet, Seppuku Station) from the
#             player's SW.GRP and run SW_TICKS ticks with zero input,
#             printing the state hash every 40 ticks
#   sw-view   the view's checks (test/viewcheck.c, docs/specs/sw-view.md)
#   sw-share  the shareware (edition 3, PORT.md 2.3): its four maps from
#             SW_SHARE_DATA's SW.GRP run 3,000 ticks each, then its level
#             tables and flow (--levels)
SW_SOURCES := $(sort $(wildcard game/sw/*.c))
SW_TEST_SOURCES := $(sort $(wildcard game/sw/test/*.c))
SW_DATA ?= $(B64_WORK)/data/sw
SW_SHARE_DATA ?= $(B64_WORK)/data/sw-shareware
SW_MAP ?= $$bullet
SW_TICKS ?= 600
SW_FIXTURES ?= $(B64_WORK)/fixtures/sw
SW_HOST_DIR := $(BUILD_DIR)/sw-host
# The oracle's build settings the port mirrors (docs/specs/sw-oracle-
# fixtures.md 1): plain char unsigned, no strict aliasing, 32-bit signed
# overflow wraps. The original's sources are compiled with warnings off
# for now (PORT.md 4).
SW_CFLAGS := -funsigned-char -fno-strict-aliasing -fwrapv -w
ifeq ($(B64_GAME),sw)
B64_SOURCES += $(SW_SOURCES)
B64_CODE_UNIT_FRAGMENTS += game/sw/units.def
# The game's cart code is optimised for size, as Blood's. The original's
# sources compile with warnings off, and int* meets int32_t* (long on the
# cart) where the original assumed one type: -fpermissive (PORT.md 4).
$(BUILD_DIR)/cart/game/sw/%.o: N64_CFLAGS += -Os -std=gnu99 $(SW_CFLAGS) -fpermissive -Igame/sw -Igame/sw/compat
$(BUILD_DIR)/host/game/sw/%.o: COMMON += -std=gnu99 $(SW_CFLAGS) -Igame/sw -Igame/sw/compat
endif
SW_HOST_OBJECTS := $(addprefix $(SW_HOST_DIR)/,$(SW_SOURCES:.c=.o))
SW_HARNESS_OBJECTS := $(addprefix $(SW_HOST_DIR)/,$(SW_TEST_SOURCES:.c=.o) engine/world/test/support.o \
 engine/world/test/host.o $(WORLD_SOURCES:.c=.o) engine/save/save_codec.o engine/save/save_free.o)
.PHONY: sw-objs sw-host sw-run sw-trace sw-units sw-unitcheck sw-view sw-share sw-save sw-derived
# The harness build instruments every game file: the code-unit guard
# (test/guard.c) sees each entry into a unit's section (swunit.h).
$(SW_HOST_DIR)/game/sw/%.o: game/sw/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=gnu99 -O2 -g $(COMMON) $(SW_CFLAGS) -Igame/sw -Igame/sw/compat -D_POSIX_C_SOURCE=200809L \
	 -DB64_HOST=1 -finstrument-functions -MMD -MP -c $< -o $@
$(SW_HOST_DIR)/engine/%.o: engine/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -MMD -MP -c $< -o $@
sw-objs: $(SW_HOST_OBJECTS)
$(SW_HOST_DIR)/sw-host: $(SW_HOST_OBJECTS) $(SW_HARNESS_OBJECTS)
	$(HOST_CC) -m32 -o $@ $^ -lm
sw-host: $(SW_HOST_DIR)/sw-host
sw-run: $(SW_HOST_DIR)/sw-host
	$< --data $(SW_DATA) --map '$(SW_MAP)' --ticks $(SW_TICKS)
sw-share: $(SW_HOST_DIR)/sw-host
	for m in '$$bullet' '$$dozer' '$$shrine' '$$woods'; do $< --data $(SW_SHARE_DATA) --map "$$m" --ticks 3000 || exit 1; done
	$< --data $(SW_SHARE_DATA) --map '$$bullet' --levels
	! $< --data $(SW_SHARE_DATA) --map '$$bullet' --levels-break
# make sw-derived OUT=DIR [SW_GRP=FILE]: the palette swaps the game builds
# at boot (colormap.c's InitPalette, built with SW_DERIVED, over
# tool/lookup.c's lookup maker) from the GRP's PALETTE.DAT (read by
# tool/derived.c), written as DIR/palookup.bin and DIR/transluc.bin
# (docs/specs/sw-data.md 2, the maker from 2.1) and
# checked by SHA-256: the registered, shareware, Twin Dragon and Wanton
# Destruction GRPs give the same bytes. tools/build.py makes them so.
SW_GRP ?= $(SW_DATA)/SW.GRP
SW_DERIVED_TOOL := $(BUILD_DIR)/sw-derived/sw-derived
SW_PALOOKUP_SHA256 := 1fb6dcc404d8d844fcb99bf2b4e90b3ebea85a651f2cd161d353440011d97c63
SW_TRANSLUC_SHA256 := 917cec616fe4cd00b1721d4ee0def9945232ddf9d816c5ad9e4d25fff5d195c2
$(SW_DERIVED_TOOL): game/sw/tool/derived.c game/sw/tool/lookup.c game/sw/colormap.c $(wildcard game/sw/*.h game/sw/compat/*.h) | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=gnu99 -O2 $(COMMON) $(SW_CFLAGS) -Igame/sw -Igame/sw/compat -D_POSIX_C_SOURCE=200809L \
	 -DB64_HOST=1 -DSW_DERIVED -o $@ game/sw/tool/derived.c game/sw/tool/lookup.c game/sw/colormap.c
sw-derived: $(SW_DERIVED_TOOL)
	@[ -n "$(OUT)" ] || { echo "sw-derived: give OUT=DIR"; exit 1; }
	@mkdir -p $(OUT)
	$< $(SW_GRP) $(OUT)
	@cd $(OUT) && printf '%s  palookup.bin\n%s  transluc.bin\n' $(SW_PALOOKUP_SHA256) $(SW_TRANSLUC_SHA256) | sha256sum -c
# The oracle's sets (docs/specs/sw-oracle-fixtures.md): replay the
# packets, every tick's state hash must be the oracle's; then the negative
# controls (swbullet and dmtank, input one tick late; swbullet with its
# sector groups as stored, not as the cook moves them: must be caught); and
# the game state row's overflow: swbullet's region capped 8 KiB above its
# map start must stop the run naming the pool. Then the pad's path into the
# game's packet (test/padcheck.c) and its negative control (strafe sign
# turned: must fail).
SW_TRACE = $(SW_HOST_DIR)/sw-host --data $(SW_DATA)
SW_SET = --input $(SW_FIXTURES)/input/$(1)-walk-p0.txt --hashes $(SW_FIXTURES)/trace/$(1)/walk.hashes \
 --trace $(SW_FIXTURES)/trace/$(1)/walk.trace
SW_DMTANK = --map tank --input $(SW_FIXTURES)/input/dmtank-duel-p0.txt --input $(SW_FIXTURES)/input/dmtank-duel-p1.txt \
 --hashes $(SW_FIXTURES)/trace/dmtank/duel.hashes --trace $(SW_FIXTURES)/trace/dmtank/duel.trace
sw-trace: $(SW_HOST_DIR)/sw-host
	$(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet)
	$(SW_TRACE) --loose $(SW_DATA)/dragon --map '$$whirl' $(call SW_SET,tdwhirl)
	$(SW_TRACE) --grp WT.GRP --map '$$whirl' $(call SW_SET,wtwhirl)
	$(SW_TRACE) $(SW_DMTANK)
	! $(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --negative
	! $(SW_TRACE) $(SW_DMTANK) --negative
	! $(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --no-cook
	@out=$$($(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --heap-cap 138096 2>&1); code=$$?; \
	 echo "$$out" | grep 'pool sw game state'; \
	 if [ $$code -ne 0 ] && echo "$$out" | grep -q 'pool sw game state: [0-9]* bytes asked'; \
	 then echo "heap overflow negative control: PASS"; else echo "heap overflow negative control: FAIL (exit $$code)"; exit 1; fi
	$(SW_TRACE) --map '$$bullet' --pad-check
	! $(SW_TRACE) --map '$$bullet' --pad-check --pad-flip
	$(SW_TRACE) --map '$$bullet' --levels
	$(SW_TRACE) --loose $(SW_DATA)/dragon --map '$$whirl' --levels
	$(SW_TRACE) --grp WT.GRP --map '$$bullet' --levels
	! $(SW_TRACE) --grp WT.GRP --map '$$bullet' --levels-break
# The code units (swunit.h), after `make elf B64_GAME=sw` (frames are the
# linked cart ELF's unit pages): every map of the three editions starts
# and runs 3,000 ticks with the guard on and prints its closure in frames
# against the map start and pause rules; the oracle's four sets with the
# guard on; negative controls (a family the swbullet set runs, and each
# transient unit, dropped: the run must stop naming the unit). test/units.py.
sw-units: $(SW_HOST_DIR)/sw-host
	$(PYTHON) game/sw/test/units.py --host $< --data $(SW_DATA) --fixtures $(SW_FIXTURES) --elf $(ELF)
# The units on the linked cart ELF (test/unitcheck.py: page budgets, no
# reference into a transient unit but the engine's dispatch, no resident
# code reference into a unit, none between units); then its negative
# control (a family unit checked as transient must fail on its state tables).
sw-unitcheck:
	$(PYTHON) game/sw/test/unitcheck.py $(ELF)
	@if $(PYTHON) game/sw/test/unitcheck.py --control $(ELF) > $(BUILD_DIR)/sw-unitcheck-control.txt; \
	 then echo "sw-unitcheck negative control: FAIL (passed)"; exit 1; \
	 else echo "sw-unitcheck negative control: PASS ($$(grep -c 'refers to transient ai_bunny' \
	 $(BUILD_DIR)/sw-unitcheck-control.txt) resident references into ai_bunny)"; fi
# The view (test/viewcheck.c): the picture fixtures' view records of the
# three sets (camera, overlap view, surface overrides, no TV tile views with
# the screens' ART kept, the mirror table, voxel marking, the player's sprite
# in mirrors); the four
# oracle sets replayed with every player's view drawn after every tick (the
# state unchanged by each, the oracle's hashes kept); then the negative
# controls, each caught by its own message: the camera moved one unit,
# voxels off, and a view
# that writes a surface's stat, a camera sprite's turn or the player record.
SW_PIC = $(SW_TRACE) --map '$$bullet' --pic $(SW_FIXTURES)/pic/bullet
SW_CAUGHT = out=$$($(1) 2>&1); code=$$?; \
 if [ $$code -ne 0 ] && echo "$$out" | grep -q '$(2)'; then echo "negative control ($(3)): caught"; \
 else echo "$$out" | tail -5; echo "negative control ($(3)): NOT CAUGHT (exit $$code)"; exit 1; fi
sw-view: $(SW_HOST_DIR)/sw-host
	$(SW_PIC)
	$(SW_TRACE) --map '$$shrine' --pic $(SW_FIXTURES)/pic/shrine
	$(SW_TRACE) --loose $(SW_DATA)/dragon --map '$$tank' --pic $(SW_FIXTURES)/pic/tdtank
	$(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --view
	$(SW_TRACE) --loose $(SW_DATA)/dragon --map '$$whirl' $(call SW_SET,tdwhirl) --view
	$(SW_TRACE) --grp WT.GRP --map '$$whirl' $(call SW_SET,wtwhirl) --view
	$(SW_TRACE) $(SW_DMTANK) --view
	@$(call SW_CAUGHT,$(SW_PIC) --pic-shift 1,FAIL start-320x200: camera,camera moved)
	@$(call SW_CAUGHT,$(SW_PIC) --pic-voxels-off,no entry of the pose.s voxel tile marked,voxels off)
	@$(call SW_CAUGHT,$(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --view-poison 1,the drawn views changed the state,view writes a surface stat)
	@$(call SW_CAUGHT,$(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --view-poison 2,the drawn views changed the state,view turns a camera sprite)
	@$(call SW_CAUGHT,$(SW_TRACE) --map '$$bullet' $(call SW_SET,swbullet) --view-poison 3,the drawn views changed the state,view writes the player record)
-include $(SW_HOST_OBJECTS:.o=.d) $(SW_HARNESS_OBJECTS:.o=.d)
# Saves (docs/specs/sw-save.md 7.2, test/saves.c): the save fixtures'
# sets with a save and load at every point through the engine's path (base
# rebuilt and equal to the first map start's, free records cleared, coded,
# loaded), every later tick equal to the oracle's uninterrupted run (the
# long sets with the god switch on). Then the negative controls, each must
# differ: the reference's generator reset (swbullet), its timing reset
# (tdwhirl, at 451), the free slots' map-start filler (swyamato, 9,000).
SW_SAVE_FIX = $(SW_FIXTURES)/save
SW_SAVE_DIR = $(SW_HOST_DIR)/save
SW_SAVE_SHORT = --input $(SW_SAVE_FIX)/input/$(1)-walk-p0.txt --hashes $(SW_SAVE_FIX)/trace/$(1)/walk.hashes \
 --trace $(SW_SAVE_FIX)/trace/$(1)/walk.trace
SW_SAVE_LONG = --god --input $(SW_SAVE_FIX)/input/sw$(1)-long-p0.txt --hashes $(SW_SAVE_FIX)/trace/sw$(1)/long.hashes \
 --trace $(SW_SAVE_FIX)/trace/sw$(1)/long.trace
SW_SAVE_POINTS = 1500,3000,4500,6000,7500,9000
sw-save: $(SW_HOST_DIR)/sw-host
	@mkdir -p $(SW_SAVE_DIR)
	$(SW_TRACE) --map '$$bullet' $(call SW_SAVE_SHORT,swbullet) --save-at 300
	$(SW_TRACE) --loose $(SW_DATA)/dragon --map '$$whirl' $(call SW_SAVE_SHORT,tdwhirl) --save-at 450
	$(SW_TRACE) --grp WT.GRP --map '$$whirl' $(call SW_SAVE_SHORT,wtwhirl) --save-at 300
	for s in yamato dozer seabase; do \
	 $(SW_TRACE) --map "\$$$$s" $(call SW_SAVE_LONG,$$s) --save-at $(SW_SAVE_POINTS) \
	  > $(SW_SAVE_DIR)/sw$$s.log 2>&1; code=$$?; grep 'sw-save\|sw-replay\|^  ' $(SW_SAVE_DIR)/sw$$s.log; \
	 [ $$code -eq 0 ] || exit 1; done
	! $(SW_TRACE) --map '$$bullet' $(call SW_SAVE_SHORT,swbullet) --save-at 300 --save-neg seed
	! $(SW_TRACE) --loose $(SW_DATA)/dragon --map '$$whirl' $(call SW_SAVE_SHORT,tdwhirl) --save-at 450 --save-neg timing
	! $(SW_TRACE) --map '$$yamato' $(call SW_SAVE_LONG,yamato) --save-at 9000 --save-neg filler
