# SPDX-License-Identifier: MIT
# engine/save: saved games (include/b64/save.h, docs/formats/n64-save.md).
# api.c and anim.c (a save's picanm records) are resident; save_entry.c,
# save_codec.c, save_store.c, save_settings.c, save_free.c and the cart
# medium are code unit `save` (engine/code/units.def).
B64_SOURCES += engine/save/api.c engine/save/save_entry.c engine/save/save_codec.c engine/save/save_store.c \
 engine/save/save_settings.c engine/save/save_free.c engine/save/anim.c
B64_HOST_SOURCES += plat/host/save.c
B64_CART_SOURCES += plat/n64/save.c
# Code unit `save` is built for size on the cart (docs/design/codefit.md):
# 3 pages, not 4, so that a match pause's settings swap and a single
# player's pause fit beside the largest map closures.
$(BUILD_DIR)/cart/engine/save/save_%.o $(BUILD_DIR)/cart/plat/n64/save.o: N64_CFLAGS += -Os

# save-unit: the store and the settings record over the host medium alone
# (part of `make unit`); the medium file lives in the test directory.
SAVE_TEST_DIR := $(BUILD_DIR)/save-test
SAVE_TEST_CC = $(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1
SAVE_TEST_SOURCES := engine/save/test/store-test.c engine/save/save_store.c engine/save/save_settings.c plat/host/save.c \
 engine/res/filetable.c
B64_UNIT_TESTS += save-unit
.PHONY: save-unit
$(SAVE_TEST_DIR)/store-test: $(SAVE_TEST_SOURCES) engine/save/store.h engine/save/medium.h include/b64/save.h include/b64/res.h
	@mkdir -p $(dir $@)
	$(SAVE_TEST_CC) -o $@ $(SAVE_TEST_SOURCES)
save-unit: $(SAVE_TEST_DIR)/store-test
	B64_SAVE_FILE=$(SAVE_TEST_DIR)/store-test.fla $<

# codec-unit: the codec alone (part of `make unit`). save-sizes: the codec on
# the game's save streams, SAVE_BASE the map-start stream, SAVE_DUMPS the
# saves (blood-trace --save-dump); one size line per save.
B64_UNIT_TESTS += codec-unit
.PHONY: codec-unit save-sizes
$(SAVE_TEST_DIR)/codec-test: engine/save/test/codec-test.c engine/save/save_codec.c engine/save/call.h include/b64/save.h
	@mkdir -p $(dir $@)
	$(SAVE_TEST_CC) -o $@ engine/save/test/codec-test.c engine/save/save_codec.c
codec-unit: $(SAVE_TEST_DIR)/codec-test
	$<
save-sizes: $(SAVE_TEST_DIR)/codec-test
	$< $(SAVE_BASE) $(SAVE_DUMPS)

# save-late: a save over the largest copy unless its free records are saved
# as the base's (n64-save.md 3.1): E4M7 saved after game tick 1800, loaded
# and run on 600 ticks against the plain run (test/run/save-late.py). It
# needs the retail data and a scene build of its own (BUILD_DIR/save-late),
# so it is a save gate, not part of `make unit`.
.PHONY: save-late
save-late:
	BUILD_DIR=$(BUILD_DIR)/save-late $(PYTHON) test/run/save-late.py
