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
SW_SOURCES := $(sort $(wildcard game/sw/*.c))
SW_TEST_SOURCES := $(sort $(wildcard game/sw/test/*.c))
SW_DATA ?= $(B64_WORK)/data/sw
SW_MAP ?= $$bullet
SW_TICKS ?= 600
SW_FIXTURES ?= $(B64_WORK)/fixtures/sw
SW_HOST_DIR := $(BUILD_DIR)/sw-host
# The oracle's build settings the port mirrors (docs/specs/sw-oracle-
# fixtures.md 1): plain char unsigned, no strict aliasing, 32-bit signed
# overflow wraps. The original's sources are compiled with warnings off
# for now (PORT.md 4).
SW_CFLAGS := -funsigned-char -fno-strict-aliasing -fwrapv -w
SW_HOST_OBJECTS := $(addprefix $(SW_HOST_DIR)/,$(SW_SOURCES:.c=.o))
SW_HARNESS_OBJECTS := $(addprefix $(SW_HOST_DIR)/,$(SW_TEST_SOURCES:.c=.o) engine/world/test/support.o \
 engine/world/test/host.o $(WORLD_SOURCES:.c=.o))
.PHONY: sw-objs sw-host sw-run sw-trace
$(SW_HOST_DIR)/game/sw/%.o: game/sw/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=gnu99 -O2 -g $(COMMON) $(SW_CFLAGS) -Igame/sw -Igame/sw/compat -D_POSIX_C_SOURCE=200809L \
	 -DB64_HOST=1 -MMD -MP -c $< -o $@
$(SW_HOST_DIR)/engine/%.o: engine/%.c | $(GEN)/build_id.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -MMD -MP -c $< -o $@
sw-objs: $(SW_HOST_OBJECTS)
$(SW_HOST_DIR)/sw-host: $(SW_HOST_OBJECTS) $(SW_HARNESS_OBJECTS)
	$(HOST_CC) -m32 -o $@ $^ -lm
sw-host: $(SW_HOST_DIR)/sw-host
sw-run: $(SW_HOST_DIR)/sw-host
	$< --data $(SW_DATA) --map '$(SW_MAP)' --ticks $(SW_TICKS)
# The oracle's sets (docs/specs/sw-oracle-fixtures.md): replay the
# packets, every tick's state hash must be the oracle's; then the negative
# controls (swbullet and dmtank, input one tick late: must be caught).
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
-include $(SW_HOST_OBJECTS:.o=.d)
