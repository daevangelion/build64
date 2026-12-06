# SPDX-License-Identifier: MIT
# engine/world: the Build world model and API (include/b64/build.h).
WORLD_SOURCES := engine/world/world.c engine/world/sprites.c engine/world/math.c engine/world/sector.c \
 engine/world/tiles.c engine/world/geom.c engine/world/zrange.c engine/world/hit.c engine/world/clip.c \
 engine/world/cache.c engine/world/mapload_world.c engine/world/init_math.c engine/world/net_lists.c
B64_SOURCES += $(WORLD_SOURCES)

# Host test programs: engine/world alone plus engine/world/test, compiled
# with the host build's flags and their own choice of the domain policy
# (WORLD_STRICT, engine/world/wintern.h).
#   world-unit    synthetic worlds and spec vectors with the shipping
#                 policy, then the fatal paths with the test build's
#                 policy; needs no game data (part of `make unit`)
#   world-replay  replays the recorded oracle calls; reads the fixtures and
#                 the data extract at run time; the texel query sweeps every
#                 texel of both ART sets through the cooked masks
#                 (tools/cook/n64_masks.py, docs/formats/n64-masks.md)
#   world-replay-sw  replays Shadow Warrior's probe sets (docs/specs/sw-sim.md
#                 3.1) in BUILD_VARIANT_3DR, then its negative controls
WORLD_FIXTURES ?= $(B64_WORK)/fixtures
WORLD_SW_FIXTURES ?= $(B64_WORK)/fixtures/sw/sim
WORLD_DATA ?= $(B64_WORK)/data/blood
WORLD_REPLAY_ARGS ?=
WORLD_TEST_DIR := $(BUILD_DIR)/world-test
WORLD_TEST_CC = $(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1
WORLD_TEST_COMMON := engine/world/test/support.c engine/world/test/host.c $(WORLD_SOURCES)
WORLD_TEST_DEPS := $(WORLD_TEST_COMMON) engine/world/wintern.h engine/world/test/support.h \
 engine/world/test/art.c engine/world/test/synth.h include/b64/build.h include/b64/eng.h
B64_UNIT_TESTS += world-unit
.PHONY: world-unit world-replay world-replay-sw
$(WORLD_TEST_DIR)/world-unit: engine/world/test/unit.c $(WORLD_TEST_DEPS)
	@mkdir -p $(dir $@)
	$(WORLD_TEST_CC) -DWORLD_STRICT=0 -o $@ engine/world/test/unit.c $(WORLD_TEST_COMMON)
$(WORLD_TEST_DIR)/world-strict: engine/world/test/strict.c $(WORLD_TEST_DEPS)
	@mkdir -p $(dir $@)
	$(WORLD_TEST_CC) -DWORLD_STRICT=1 -o $@ engine/world/test/strict.c $(WORLD_TEST_COMMON)
$(WORLD_TEST_DIR)/world-replay: engine/world/test/replay.c $(WORLD_TEST_DEPS) engine/res/lz.c engine/res/lz.h engine/res/filetable.c \
 engine/res/init_filetable.c engine/res/maskbits.c engine/res/mapload_maskbits.c
	@mkdir -p $(dir $@)
	$(WORLD_TEST_CC) -DWORLD_STRICT=0 -o $@ engine/world/test/replay.c engine/world/test/art.c engine/res/maskbits.c \
	 engine/res/mapload_maskbits.c engine/res/lz.c engine/res/filetable.c engine/res/init_filetable.c $(WORLD_TEST_COMMON)
$(WORLD_TEST_DIR)/masks.pack: tools/cook/n64_masks.py FORCE
	@mkdir -p $(dir $@)
	$(PYTHON) -m tools.cook.n64_masks --data $(WORLD_DATA) -o $@
world-unit: $(WORLD_TEST_DIR)/world-unit $(WORLD_TEST_DIR)/world-strict
	$(WORLD_TEST_DIR)/world-unit
	$(WORLD_TEST_DIR)/world-strict
world-replay: $(WORLD_TEST_DIR)/world-replay $(WORLD_TEST_DIR)/masks.pack
	$< --fixtures $(WORLD_FIXTURES) --data $(WORLD_DATA) --masks $(WORLD_TEST_DIR)/masks.pack $(WORLD_REPLAY_ARGS)
	$< --fixtures $(WORLD_FIXTURES) --data $(WORLD_DATA) --negative
world-replay-sw: $(WORLD_TEST_DIR)/world-replay
	$< --sw --fixtures $(WORLD_SW_FIXTURES) $(WORLD_REPLAY_ARGS)
	$< --sw --fixtures $(WORLD_SW_FIXTURES) --negative
