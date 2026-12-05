# SPDX-License-Identifier: MIT
# engine/res: the cart pack, the map loader, the tile cache, the game
# resources and the engine side of the game link.
# B64_PACK names a cooked pack (tools/cook/n64_pack.py); it is bound into
# the ROM at B64_PACK_OFFSET, where the host reads it through --cart too.
# Without a pack only scenes that load no map can run.
B64_SOURCES += engine/res/pack.c engine/res/map.c engine/res/tilecache.c engine/res/resources.c engine/res/glue.c \
 engine/res/masks.c engine/res/maskbits.c engine/res/lz.c engine/res/mapload_map.c engine/res/mapload_glue.c \
 engine/res/mapload_tiles.c engine/res/mapload_masks.c engine/res/mapload_maskbits.c engine/res/init_pack.c \
 engine/res/init_filetable.c engine/res/init_glue.c \
 engine/res/init_tiles.c engine/res/init_res.c engine/res/mapload_overlay.c engine/res/mapload_overcheck.c engine/res/mapload_mapcheck.c \
 engine/res/mapload_sha256.c
B64_PACK ?=
B64_PACK_OFFSET := 2097152
# A custom map's slot checks run once per join, all of it byte loops: size
# first (unit `mapload`'s pages).
$(BUILD_DIR)/cart/engine/res/mapload_mapcheck.o $(BUILD_DIR)/cart/engine/res/mapload_overcheck.o: N64_CFLAGS += -Os
B64_GENERATED_HEADERS += $(GEN)/pack_bind.h
$(GEN)/pack_bind.h: FORCE
	@$(PYTHON) tools/restab/packbind.py --pack "$(B64_PACK)" --offset $(B64_PACK_OFFSET) -o $@
ifneq ($(strip $(B64_PACK)),)
# n64tool counts offsets from the end of the 4 KiB ROM header.
B64_ROM_FILES += --offset $(shell expr $(B64_PACK_OFFSET) - 4096) $(B64_PACK)
B64_ROM_DEPS += $(B64_PACK)
endif

# lz-unit: the section codec, the cook's encoder against the engine's
# decoder (part of `make unit`; tools/restab/lz_tests.py).
LZ_TEST := $(BUILD_DIR)/res-test/lz-test
B64_UNIT_TESTS += lz-unit
.PHONY: lz-unit
$(LZ_TEST): engine/res/test/lz-test.c engine/res/lz.c engine/res/lz.h engine/res/filetable.c include/b64/res.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -o $@ \
	 engine/res/test/lz-test.c engine/res/lz.c engine/res/filetable.c
lz-unit: $(LZ_TEST) | $(TMPDIR)
	$(PYTHON) tools/restab/lz_tests.py --decoder $(LZ_TEST)

# tilesize-unit: the tile directory's size codes, the cook's encoder against
# the tile cache's decoder (part of `make unit`; tools/cook/sizecode_tests.py).
TILESIZE_TEST := $(BUILD_DIR)/res-test/tilesize-test
B64_UNIT_TESTS += tilesize-unit
.PHONY: tilesize-unit
$(TILESIZE_TEST): engine/res/test/tilesize-test.c engine/res/tilesize.h
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -o $@ engine/res/test/tilesize-test.c
tilesize-unit: $(TILESIZE_TEST) | $(TMPDIR)
	$(PYTHON) tools/cook/sizecode_tests.py --decoder $(TILESIZE_TEST)

# overlay-fuzz: a custom map's slot check (b64_overlay_check) under
# libFuzzer; overlay-check: the same harness on given files. Clang only;
# run by test/run/custom-fuzz.py (docs/formats/n64-custom.md 6).
FUZZ_CC ?= clang
OVERLAY_FUZZ_SOURCES := engine/res/test/overlay-fuzz.c engine/res/mapload_overcheck.c engine/res/mapload_mapcheck.c \
 engine/res/mapload_sha256.c engine/res/filetable.c
OVERLAY_FUZZ_FLAGS := -std=c99 -O1 -g $(WARN) -I. -Iinclude -DB64_HOST=1 -fno-sanitize-recover=undefined
.PHONY: overlay-fuzz
overlay-fuzz: $(BUILD_DIR)/res-test/overlay-fuzz $(BUILD_DIR)/res-test/overlay-check
$(BUILD_DIR)/res-test/overlay-fuzz: $(OVERLAY_FUZZ_SOURCES) engine/res/overlay.h engine/res/sha256.h
	@mkdir -p $(dir $@)
	$(FUZZ_CC) $(OVERLAY_FUZZ_FLAGS) -fsanitize=fuzzer,address,undefined -o $@ $(OVERLAY_FUZZ_SOURCES)
$(BUILD_DIR)/res-test/overlay-check: $(OVERLAY_FUZZ_SOURCES) engine/res/overlay.h engine/res/sha256.h
	@mkdir -p $(dir $@)
	$(FUZZ_CC) $(OVERLAY_FUZZ_FLAGS) -DB64_OVERLAY_CHECK_MAIN -fsanitize=address,undefined -o $@ $(OVERLAY_FUZZ_SOURCES)
