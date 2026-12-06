# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054 (originally ac3n64 04134cc).
#
# Targets: host (default), unit, rom, elf, provcheck, sdk-check, routes, pc.
# The host build is -m32 and carves the same pools as the cart; it is laid
# out from the linked cart ELF (generated/cart_layout.h), so `make host`
# links the cart first and the resident image row is gated in both builds.
#
# Module fragments (engine/*/module.mk, plat/*/module.mk, game/*/module.mk)
# add to the build without editing this file. They append only (paths
# relative to the repository):
#   B64_SOURCES              .c sources common to host and cart
#   B64_HOST_SOURCES         host-only .c
#   B64_PC_SOURCES           PC-only .c (`make pc`, plat/sdl)
#   B64_PC_REPLACES          host-only sources the PC build leaves out
#   B64_CART_SOURCES         cart-only .c/.S
#   B64_UNIT_SOURCES         host unit-test .c
#   B64_CART_LIBS            linker flags/archives before the SDK libraries,
#                            in dependency order
#   B64_SDK_DEPS             targets required before cart compilation/linking
#   B64_CODE_UNIT_FRAGMENTS  units.def-format files, merged with the base
#                            list; unit NAME exports
#                            uint32_t b64_unit_NAME(uint32_t) (engine/code)
#   B64_GENERATED_HEADERS    generated files required before either compile
#   B64_ROM_FILES            n64tool flags/files after the SDK defaults
#                            (including --offset if needed)
#   B64_ROM_DEPS             file prerequisites of B64_ROM_FILES
#   B64_UNIT_TESTS           phony targets `make unit` also runs
# B64_SCENE_TEST_SOURCES (command line only) adds common sources for one
# explicit scene probe; it never replaces module sources.
# Fragments may define their own rules using BUILD_DIR, GEN, PYTHON, HOST_CC
# and N64_*; they must not replace the variables and targets owned here.
# tools/cook/*.mk are included the same way for cook targets.
.DEFAULT_GOAL := host
# Work root for data, scratch, caches, fixtures and evidence (docs/BUILDING.md).
B64_WORK ?= $(HOME)/work/build64
export B64_WORK
BUILD_DIR ?= $(B64_WORK)/builds/default
BUILD_DIR := $(abspath $(BUILD_DIR))
TMPDIR ?= $(BUILD_DIR)/tmp
export TMPDIR
N64_INST ?= $(HOME)/sdks/n64-sdk-build64
N64_GCCPREFIX ?= $(HOME)/sdks/mips64-toolchain
LIBDRAGON_REV := 87ae4713d92227df32d9fee8fe2637786bd827c4
N64_TLBCODE := 1
export N64_INST N64_GCCPREFIX BUILD_DIR
N64_TLBCODE_UNITS := $(BUILD_DIR)/units.json
SCENE ?= test/scenes/boot.route
HOST_CC ?= cc
PYTHON ?= python3
# The only build variant (architecture D10): 1 adds the test probes.
B64_TEST ?= 0
ENGINE := engine/core/eng.c engine/core/log.c engine/core/rng.c engine/core/fmt.c engine/core/unwind.c \
 engine/mem/budget.c engine/mem/pool.c engine/io/io.c engine/res/filetable.c engine/in/in.c \
 engine/test/route.c engine/test/card.c engine/code/code.c engine/code/init.c engine/code/test.c
WARN := -Wall -Wextra -Werror
COMMON := -I. -Iinclude -I$(BUILD_DIR)/generated -ffp-contract=off -fno-fast-math
ROM := $(BUILD_DIR)/build64.z64
ELF := $(BUILD_DIR)/build64.elf
GEN := $(BUILD_DIR)/generated
-include $(sort $(wildcard engine/*/module.mk plat/*/module.mk game/*/module.mk))
HOST_SOURCES := $(ENGINE) $(B64_SOURCES) $(B64_SCENE_TEST_SOURCES) plat/host/sys.c plat/host/main.c engine/test/unit.c $(B64_HOST_SOURCES) $(B64_UNIT_SOURCES)
CART_SOURCES := $(ENGINE) $(B64_SOURCES) $(B64_SCENE_TEST_SOURCES) plat/n64/sys.c plat/n64/main.c plat/n64/heap.c plat/n64/surfaces.c plat/n64/code.c plat/n64/fatal.c plat/n64/fmt-sdk.c plat/n64/start.S $(B64_CART_SOURCES)
HOST_OBJECTS := $(addprefix $(BUILD_DIR)/host/,$(HOST_SOURCES:.c=.o))
ROM_OBJECTS := $(addprefix $(BUILD_DIR)/cart/,$(patsubst %.S,%.o,$(CART_SOURCES:.c=.o)))
.PHONY: host rom elf unit routes provcheck sdk-check FORCE build-id
FORCE:
$(TMPDIR):
	@mkdir -p $@
build-id: $(GEN)/build_id.h
$(GEN)/build_id.h: FORCE
	@$(PYTHON) test/run/build-id.py --toolchain-prefix "$(N64_GCCPREFIX)" --test $(B64_TEST) $(foreach source,$(B64_SCENE_TEST_SOURCES),--scene-test-source $(source)) -o $@
# ROUTE_PAD (bytes) pads the embedded blob so that scenes of one size class
# link to the same layout (test/run/campaign.py: one relink per scene). Only
# the objects that include the header (their .d files) depend on its content.
# ROUTE_HEAD (any value) embeds a game scene's head only, the rest read from
# the ROM as for a scene over B64_ROUTE_EMBED (test/run/settings-swap.sh).
$(GEN)/route_blob.h: FORCE
	@$(PYTHON) tools/routec/routec.py $(SCENE) --header $(if $(ROUTE_PAD),--pad $(ROUTE_PAD)) $(if $(ROUTE_HEAD),--head-only) -o $@
# tlbcode pack updates the ELF build ID in place: calibrate only after pack.
$(GEN)/cart_layout.h: $(ROM) test/run/cart-layout.py test/run/size_gate
	@$(PYTHON) test/run/size_gate $(ELF) --json $(BUILD_DIR)/size.json $(if $(B64_POOLS),--pools $(B64_POOLS)) >/dev/null
	@$(PYTHON) test/run/cart-layout.py $(ELF) $@
$(BUILD_DIR)/host/%.o: %.c $(GEN)/build_id.h $(GEN)/units.h $(GEN)/cart_layout.h $(B64_GENERATED_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -MMD -MP -c $< -o $@
# The units that step aside during a map load (code_aside: split, bake) and
# the selftest's unit `test`: in the host build their code and read-only
# data go to section b64u_UNIT, the range plat/host/sys.c's pointer check
# scans resident data for (units.def lists the same objects).
HOST_ASIDE_test := engine/code/test.o
HOST_ASIDE_split := engine/render/views.o engine/test/split.o engine/ui/split.o
HOST_ASIDE_bake := $(if $(filter 1,$(B64_BAKE)),engine/render/bake_unit.o)
HOST_ASIDE_SECTIONS := .text .text.unlikely .text.hot .text.startup .rodata .rodata.str1.1 .rodata.str1.4 \
 .rodata.str1.32 .rodata.cst4 .rodata.cst8 .rodata.cst16 .rodata.cst32
define host_aside
$(addprefix $(BUILD_DIR)/host/,$(HOST_ASIDE_$(1))): $(BUILD_DIR)/host/%.o: %.c $(GEN)/build_id.h $(GEN)/units.h $(GEN)/cart_layout.h $(B64_GENERATED_HEADERS)
	@mkdir -p $$(dir $$@)
	$$(HOST_CC) -m32 -std=c99 -O2 -g $$(WARN) $$(COMMON) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -MMD -MP -c $$< -o $$@
	objcopy $(foreach s,$(HOST_ASIDE_SECTIONS),--rename-section $(s)=b64u_$(1)) $$@
endef
$(foreach u,test split bake,$(if $(HOST_ASIDE_$(u)),$(eval $(call host_aside,$(u)))))
$(BUILD_DIR)/host/b64-host: $(HOST_OBJECTS)
	$(HOST_CC) -m32 -o $@ $^
host: $(BUILD_DIR)/host/b64-host
# The PC build (plat/sdl/module.mk): the host build's engine and game on
# SDL2 and OpenGL, the same -m32 memory model, the route of SCENE embedded.
PC_SOURCES := $(ENGINE) $(B64_SOURCES) $(B64_SCENE_TEST_SOURCES) plat/host/sys.c $(filter-out $(B64_PC_REPLACES),$(B64_HOST_SOURCES)) $(B64_PC_SOURCES)
PC_OBJECTS := $(addprefix $(BUILD_DIR)/pc/,$(PC_SOURCES:.c=.o))
$(BUILD_DIR)/pc/%.o: %.c $(GEN)/build_id.h $(GEN)/units.h $(GEN)/cart_layout.h $(GEN)/route_blob.h $(B64_GENERATED_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -m32 -std=c99 -O2 -g $(WARN) $(COMMON) $(PC_SDL_CFLAGS) -D_POSIX_C_SOURCE=200809L -DB64_HOST=1 -DB64_PC=1 -MMD -MP -c $< -o $@
$(BUILD_DIR)/pc/b64-pc: $(PC_OBJECTS)
	$(HOST_CC) -m32 -o $@ $^ $(PC_SDL_LIBS)
pc: $(BUILD_DIR)/pc/b64-pc
# The second selftest boots a console without the Expansion Pak
# (plat/host/sys.c B64_NO_PAK): the stock pool table in a build that has one.
unit: host | $(TMPDIR)
	$(BUILD_DIR)/host/b64-host --selftest
	B64_NO_PAK=1 $(BUILD_DIR)/host/b64-host --selftest
	$(PYTHON) tools/routec/tests.py
	$(PYTHON) tools/restab/tests.py --host $(BUILD_DIR)/host/b64-host
	$(PYTHON) tools/layout/tests.py
	$(PYTHON) test/run/scene-tests.py
	$(PYTHON) test/run/module-tests.py
	$(PYTHON) test/run/core-tests.py
	$(PYTHON) test/run/build-id-tests.py
routes:
	@mkdir -p $(BUILD_DIR)/routes
	$(PYTHON) tools/routec/routec.py $(SCENE) -o $(BUILD_DIR)/routes/scene.rbc
provcheck:
	$(PYTHON) tools/provcheck/provcheck.py
	$(PYTHON) tools/provcheck/provcheck.py --selftest
-include $(sort $(wildcard tools/cook/*.mk))
unit: $(B64_UNIT_TESTS)

ifeq ($(wildcard $(N64_INST)/include/n64.mk),)
rom elf sdk-check:
	@echo 'missing N64 SDK prefix: $(N64_INST)' >&2; exit 2
else
include $(N64_INST)/include/n64.mk
N64_TOOLFILES += $(B64_ROM_FILES)
N64_LDFLAGS := $(filter-out %.a,$(B64_CART_LIBS)) $(N64_LDFLAGS)
N64_CFLAGS += -std=c99 $(WARN) $(COMMON) -isystem $(N64_INCLUDEDIR) -ftrivial-auto-var-init=uninitialized
N64_CFLAGS += -Werror=unused-variable -Werror=unused-but-set-variable -Werror=unused-function -Werror=unused-parameter -Werror=unused-but-set-parameter -Werror=unused-label -Werror=unused-local-typedefs -Werror=unused-const-variable
# n64sym puts the debug info's file names in the ROM: no install or build
# locations in them, so that a ROM's bytes do not depend on where the SDK,
# the toolchain and the build directory are (docs/BUILDING.md 5).
N64_CFLAGS += $(foreach p,$(sort $(N64_INST) $(realpath $(N64_INST))),-ffile-prefix-map=$(p)=n64-sdk)
N64_CFLAGS += $(foreach p,$(sort $(N64_GCCPREFIX) $(realpath $(N64_GCCPREFIX))),-ffile-prefix-map=$(p)=mips64-toolchain)
N64_CFLAGS += -ffile-prefix-map=$(BUILD_DIR)=build
# Every malloc-family entry point goes to the carved library pools (plat/n64/heap.c).
N64_LDFLAGS += --wrap malloc --wrap calloc --wrap realloc --wrap memalign --wrap free --wrap sbrk --wrap sbrk_top
N64_LDFLAGS += --wrap _malloc_r --wrap _calloc_r --wrap _realloc_r --wrap _memalign_r --wrap _free_r --wrap _sbrk_r
N64_LDFLAGS += --wrap malloc_usable_size --wrap mallinfo --wrap valloc --wrap pvalloc --wrap realloc_uncached --wrap _valloc_r --wrap _pvalloc_r
N64_LDFLAGS += --wrap _malloc_usable_size_r --wrap _mallinfo_r
# Hot code order: plat/n64/hot.ld places the listed functions first in .text;
# a game with its own layout has plat/n64/hot-$(B64_GAME).ld instead.
HOT_LD := $(or $(wildcard plat/n64/hot-$(B64_GAME).ld),plat/n64/hot.ld)
N64_LDFLAGS += --section-ordering-file=$(abspath $(HOT_LD))
# One diagnostics path in every profile: compact fatal screen, the engine's
# own integer formatter in place of the SDK's stdio engines (no inspector,
# console, printf or decimal-float code in the image).
N64_LDFLAGS += --wrap debug_assert_func_f
N64_LDFLAGS += --wrap printf --wrap fprintf --wrap vprintf --wrap vfprintf --wrap snprintf --wrap vsnprintf --wrap sprintf --wrap vsprintf
N64_LDFLAGS += --wrap fwrite --wrap fputs --wrap puts --wrap fputc --wrap putchar
N64_ROM_TITLE = "build64"
# Save medium (M5, docs/formats/n64-save.md): the 128 KiB FlashRAM.
N64_ROM_SAVETYPE = flashram
N64_ROM_EXPANSIONPAK = unused
sdk-check:
	@$(PYTHON) plat/n64/sdk-check.py "$(N64_INST)/MANIFEST.json" "$(LIBDRAGON_REV)"
# FORCE also detects removing a fragment; the generator writes only changes.
$(GEN)/units.h $(N64_TLBCODE_UNITS) &: engine/code/units.def engine/code/units.py $(sort $(B64_CODE_UNIT_FRAGMENTS)) FORCE
	@$(PYTHON) engine/code/units.py engine/code/units.def $(N64_TLBCODE_UNITS) $(GEN)/units.h $(sort $(B64_CODE_UNIT_FRAGMENTS))
$(BUILD_DIR)/cart/%.o: %.c $(GEN)/build_id.h $(GEN)/units.h $(B64_GENERATED_HEADERS) | $(GEN)/route_blob.h $(B64_SDK_DEPS)
	@mkdir -p $(dir $@)
	$(N64_CC) $(N64_CFLAGS) $(if $(filter plat/n64/%,$<),-std=gnu99) -MMD -MP -c $< -o $@
$(BUILD_DIR)/cart/%.o: %.S $(B64_GENERATED_HEADERS) | $(B64_SDK_DEPS)
	@mkdir -p $(dir $@)
	$(N64_CC) $(N64_ASFLAGS) -c $< -o $@
$(ELF): CC=$(N64_CC)
$(ELF): CXX=$(N64_CXX)
$(ELF): LDFLAGS=$(N64_LDFLAGS)
$(ELF): $(ROM_OBJECTS) $(filter %.a,$(B64_CART_LIBS)) $(B64_SDK_DEPS) $(HOT_LD) | sdk-check
elf: $(ELF)
$(ROM): $(ELF) $(B64_ROM_DEPS) test/run/size_gate test/run/fmt-link-gate.py test/run/hot-check.py test/run/rom-size-gate.py test/run/unit-refs.py
	$(PYTHON) test/run/size_gate $< --json $(BUILD_DIR)/size.json $(if $(B64_POOLS),--pools $(B64_POOLS))
	$(PYTHON) test/run/hot-check.py $(BUILD_DIR)/build64.map $(HOT_LD)
	$(PYTHON) test/run/fmt-link-gate.py $< --nm $(N64_GCCPREFIX)/bin/mips64-elf-nm --size-json $(BUILD_DIR)/size.json
	$(PYTHON) test/run/unit-refs.py $< engine/code/units.def
	$(N64_TLBCODE_TOOL) pack $< $<.tlbcode
	$(N64_SYM) --all $< $<.sym
	cp $< $<.stripped
	$(N64_STRIP) -s $<.stripped
	$(N64_ELFCOMPRESS) -o $(dir $<) -c $(N64_ROM_ELFCOMPRESS) $<.stripped
	$(N64_TOOL) $(N64_TOOLFLAGS) --output $@.tmp --align 256 $<.stripped $<.sym $<.tlbcode $(N64_TOOLFILES)
	$(N64_ED64ROMCONFIG) $(N64_ED64ROMCONFIGFLAGS) $@.tmp
	$(PYTHON) test/run/rom-size-gate.py $@.tmp
	mv $@.tmp $@
rom: $(ROM)
endif
-include $(HOST_OBJECTS:.o=.d) $(ROM_OBJECTS:.o=.d) $(PC_OBJECTS:.o=.d)
