# SPDX-License-Identifier: MIT
# engine/render: the world renderer (docs/design/render.md).
B64_SOURCES += engine/render/render.c engine/render/geom.c engine/render/walls.c engine/render/flats.c \
 engine/render/flatlive.c engine/render/flatcut.c engine/render/sprites.c engine/render/sky.c engine/render/draw2d.c \
 engine/render/views.c
# flat-unit (part of `make unit`): engine/render/flatcut.c alone on
# synthetic sectors with moved holes and door loops, and flat_keep's
# kept and repaired covers over sequences of moves.
B64_UNIT_TESTS += flat-unit
.PHONY: flat-unit
$(BUILD_DIR)/render-test/flat-unit: engine/render/test/flat-unit.c engine/render/flatcut.c engine/render/flatcut.h include/b64/build.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -o $@ engine/render/test/flat-unit.c engine/render/flatcut.c
flat-unit: $(BUILD_DIR)/render-test/flat-unit
	$<
# Cold code (runs when a sector's points move): built for size.
$(BUILD_DIR)/cart/engine/render/flatcut.o $(BUILD_DIR)/cart/engine/render/flatlive.o: N64_CFLAGS += -Os
# The static sectors' cooked lists (architecture D25): B64_BAKE=1 (the
# default, host and cart; B64_BAKE=0 opts out and leaves the `lists` row
# unused) draws static sectors from the lists the pack holds for
# the map (engine/render/bake.c, n64-pack.md 7; a map without them draws
# today's way; BAKE_CACHE=KiB the lists' cache, default 128; BAKE_BUDGET=us
# the frame end's work, default 1,000; BAKE_FULLCHECK=1 compares every
# listed sector's hashes every frame, not one frame in 8); B64_BAKE_LOG=1
# (with or without it) logs every frame from frame BAKE_LOG_FROM
# (bakeframe: lines). BAKE_COOK=1 (with B64_BAKE=1; tools/cook/n64_lists.py
# only): the host binary bakes the lists of the maps of BAKE_MAPS at their
# load (B64_BAKE_DUMP=FILE); BAKE_SW=sw|td|wt|duke in place of BAKE_MAPS:
# every map of that Shadow Warrior cart, by rule S, or of the Duke Nukem 3D
# cart, by rule D (tools/cook/n64_lists.py --sw). No effect on any other build.
B64_BAKE ?= 1
ifneq ($(filter 1,$(B64_BAKE) $(B64_BAKE_LOG)),)
B64_SOURCES += engine/render/bake.c
endif
ifeq ($(B64_BAKE),1)
COMMON += -DB64_BAKE=1 $(if $(filter 1,$(BAKE_FULLCHECK)),-DB64_BAKE_FULLCHECK=1) $(if $(BAKE_BUDGET),-DB64_BAKE_BUDGET_US=$(BAKE_BUDGET)) \
 $(if $(BAKE_CACHE),-DB64_BAKE_CACHE_KIB=$(BAKE_CACHE))
B64_SOURCES += engine/render/bake_unit.c
B64_HOST_SOURCES += plat/host/gpu-bake.c
B64_CODE_UNIT_FRAGMENTS += engine/render/bake-units.def
ifeq ($(BAKE_COOK),1)
COMMON += -DB64_BAKE_COOK=1
B64_GENERATED_HEADERS += $(GEN)/bake_ruleb.h
$(GEN)/bake_ruleb.h: tools/cook/n64_lists.py FORCE
	@$(PYTHON) -m tools.cook.n64_lists --ruleb-header $@ $(if $(BAKE_SW),--sw $(BAKE_SW),$(BAKE_MAPS))
endif
endif
ifeq ($(B64_BAKE_LOG),1)
COMMON += -DB64_BAKE_LOG=1 $(if $(BAKE_LOG_FROM),-DB64_BAKE_LOG_FROM=$(BAKE_LOG_FROM))
endif
# Diagnostic builds: runs of frames a piece stays its stand-in (geom.c,
# `standin-run:` log lines).
ifeq ($(B64_STANDIN_LOG),1)
COMMON += -DB64_STANDIN_LOG=1
endif
# Diagnostic host builds: per frame s, t spans and depth ratios as sent
# (plat/host/gpu.c, `st-frame:` log lines).
ifeq ($(B64_ST_LOG),1)
COMMON += -DB64_ST_LOG=1
endif
