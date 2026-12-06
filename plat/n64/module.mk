# SPDX-License-Identifier: MIT
# plat/n64: the cart back end of include/b64/gpu.h (rdpq triangles; docs/design/render.md 6).
B64_CART_SOURCES += plat/n64/gpu.c plat/n64/rsp_gpu.S plat/n64/display.c
# plat/n64/fmt-sdk.c: no FILE streams but stdout and stderr on the cart, so
# newlib's stream machinery (setvbuf, fflush, the stream table) and abort's
# signal path stay out of the image.
B64_CART_LIBS += --wrap setvbuf --wrap abort
# rdpq_init's transform stack, unused here (plat/n64/gpu.c): not linked.
B64_CART_LIBS += --wrap __rdpq_xform_init
# RSP microcode (the SDK's rule for rsp*.S, which the Makefile's own .S rule
# would shadow): text and data images of plat/n64/NAME.S as
# NAME_{text,data,meta}_{start,end}, in .data; a second argument names
# another section for them (read-only: a code unit's, whose symbols must
# stay 4-byte aligned: an empty meta image is then 4 bytes, not 1).
b64_comma := ,
define b64_rsp_ucode
$(BUILD_DIR)/cart/plat/n64/$(1).o: plat/n64/$(1).S | $$(B64_SDK_DEPS)
	@mkdir -p $$(dir $$@)
	$$(N64_CC) $$(N64_RSPASFLAGS) -MMD -MP -MF $$(basename $$@).d -MT $$@ -L$$(N64_LIBDIR) -nostartfiles -Wl,-Trsp.ld -Wl,--gc-sections \
	 -Wl,-Map=$$(basename $$@).map -o $$(basename $$@).elf $$<
	$$(N64_OBJCOPY) -O binary -j .text $$(basename $$@).elf $$(basename $$@).text.bin
	$$(N64_OBJCOPY) -O binary -j .data $$(basename $$@).elf $$(basename $$@).data.bin
	$$(N64_OBJCOPY) -O binary -j .meta --set-section-flags .meta=alloc,load $$(basename $$@).elf $$(basename $$@).meta.bin
	[ -s $$(basename $$@).meta.bin ] || $(if $(2),printf '\0\0\0\0',printf '\0') > $$(basename $$@).meta.bin
	cd $$(dir $$@) && for s in text data meta; do \
	 $$(N64_OBJCOPY) -I binary -O elf32-bigmips -B mips4300 --set-section-alignment .data=16 \
	  $(if $(2),--rename-section .data=$(2)$(b64_comma)alloc$(b64_comma)load$(b64_comma)readonly$(b64_comma)data$(b64_comma)contents --set-section-alignment $(2)=16) \
	  --redefine-sym _binary_$(1)_$$$${s}_bin_start=$(1)_$$$${s}_start --redefine-sym _binary_$(1)_$$$${s}_bin_end=$(1)_$$$${s}_end \
	  --redefine-sym _binary_$(1)_$$$${s}_bin_size=$(1)_$$$${s}_size $(1).$$$$s.bin $(1).$$$$s.o || exit 1; done
	$$(N64_SIZE) -G $$(basename $$@).elf
	$$(N64_LD) -relocatable $$(basename $$@).text.o $$(basename $$@).data.o $$(basename $$@).meta.o -o $$@
endef
$(eval $(call b64_rsp_ucode,rsp_gpu))
# Test builds measuring a baked static-sector path (plat/n64/rspbench.c,
# architecture D25): its overlays, the resident hook and the bench's code
# unit (which holds the overlays' images too), only with that scene source.
# RSPBENCH_FRAME: the frame measured.
ifneq ($(filter plat/n64/rspbench.c,$(B64_SCENE_TEST_SOURCES)),)
B64_CART_SOURCES += plat/n64/rsp_bake.S plat/n64/rsp_bakeclip.S plat/n64/rspbench-hook.c
B64_CODE_UNIT_FRAGMENTS += plat/n64/rspbench-units.def
$(eval $(call b64_rsp_ucode,rsp_bake,.rodata))
$(eval $(call b64_rsp_ucode,rsp_bakeclip,.rodata))
$(BUILD_DIR)/cart/plat/n64/rspbench-hook.o: N64_CFLAGS += -DRSPBENCH_FRAME=$(RSPBENCH_FRAME)
$(BUILD_DIR)/cart/plat/n64/rspbench-hook.o: $(BUILD_DIR)/rspbench.cfg
$(BUILD_DIR)/rspbench.cfg: FORCE
	@mkdir -p $(dir $@)
	@if [ ! -f $@ ] || [ "$$(cat $@)" != "$(RSPBENCH_FRAME)" ]; then echo "$(RSPBENCH_FRAME)" >$@; fi
endif
# The static sectors' cooked lists (B64_BAKE=1, the default,
# engine/render/bake.c, architecture D25): their draw overlay and back
# end. Measurement builds (B64_BAKE_LOG=1, with or without it): rsp_gpu.S
# counts its cycles (B64_RSP_CLOCK).
ifeq ($(B64_BAKE),1)
B64_CART_SOURCES += plat/n64/gpu-bake.c plat/n64/gpu-bake-unit.c plat/n64/rsp_bakedraw.S
$(eval $(call b64_rsp_ucode,rsp_bakedraw,.rodata))
endif
# B64_SND_RSP=1 (the default, architecture D5): audio decode and mix on the
# RSP (plat/n64/rsp_snd.S, docs/formats/n64-snd.md section 6.1); 0 is the
# CPU mixer (the host always mixes on its CPU); 2 also mixes every RSP
# buffer on the CPU and compares (measurement builds); 3 is 2 with one predictor
# coefficient of the RSP's off by one step (the comparison's negative
# control: it must report bad buffers). The microcode is a ROM file after
# the pack (found through the ROM's table of contents), loaded into the
# audio pool at boot: it takes no resident image. The setting is stamped
# in $(BUILD_DIR)/sndrsp.cfg, so a change recompiles plat/n64/snd.c.
B64_SND_RSP ?= 1
ifneq ($(filter-out 0 1 2 3,$(B64_SND_RSP)),)
$(error B64_SND_RSP must be 0, 1, 2 or 3, not '$(B64_SND_RSP)')
endif
$(BUILD_DIR)/cart/plat/n64/snd.o: $(BUILD_DIR)/sndrsp.cfg
$(BUILD_DIR)/cart/plat/n64/snd.o: N64_CFLAGS += -DB64_SND_RSP=$(B64_SND_RSP)
$(ELF): $(BUILD_DIR)/sndrsp.cfg
$(BUILD_DIR)/sndrsp.cfg: FORCE
	@mkdir -p $(dir $@)
	@if [ ! -f $@ ] || [ "$$(cat $@)" != "$(B64_SND_RSP)" ]; then echo "$(B64_SND_RSP)" >$@; fi
ifneq ($(B64_SND_RSP),0)
RSP_SND := $(BUILD_DIR)/cart/plat/n64/rsp_snd
B64_ROM_FILES += $(RSP_SND).b64rsp
B64_ROM_DEPS += $(RSP_SND).b64rsp
$(RSP_SND).b64rsp: plat/n64/rsp_snd.S plat/n64/rsp-blob.py $(BUILD_DIR)/sndrsp.cfg | $(B64_SDK_DEPS)
	@mkdir -p $(dir $@)
	$(N64_CC) $(N64_RSPASFLAGS) -DB64_SND_RSP_FAULT=$(if $(filter 3,$(B64_SND_RSP)),1,0) -MMD -MP -MF $(RSP_SND).d -MT $@ \
	 -L$(N64_LIBDIR) -nostartfiles -Wl,-Trsp.ld -Wl,--gc-sections -Wl,-Map=$(RSP_SND).map -o $(RSP_SND).elf $<
	$(N64_OBJCOPY) -O binary -j .text $(RSP_SND).elf $(RSP_SND).text.bin
	$(N64_OBJCOPY) -O binary -j .data $(RSP_SND).elf $(RSP_SND).data.bin
	$(N64_SIZE) -G $(RSP_SND).elf
	$(PYTHON) plat/n64/rsp-blob.py $(RSP_SND).text.bin $(RSP_SND).data.bin $@
-include $(RSP_SND).d
endif
ifeq ($(B64_BAKE_LOG),1)
$(BUILD_DIR)/cart/plat/n64/rsp_gpu.o: N64_RSPASFLAGS += -DB64_RSP_CLOCK
endif
# Diagnostic builds only: libdragon's RDP validator (rdpq_debug_start, about
# 43 KB of image and 64 KiB of library heap): the build's pool table is
# the game's ($(B64_POOLS_SRC)) with image +64, libheap +64 and tiles -128 KiB, as
# $(GEN)/pools-rdpq.def (include/b64/mem.h B64_POOLS_DEF; the size gate
# reads it too), and a stock table ($(B64_POOLS_STOCK_SRC)) the same way as
# $(GEN)/pools-rdpq-stock.def.
ifeq ($(B64_RDPQ_DEBUG),1)
RDPQ_POOLS = @$(PYTHON) -c 'import re,sys; d={"image":64,"libheap":64,"tiles":-128}; sys.stdout.write(re.sub(r"(?m)^B64_POOL\((\w+),(\s*)(\d+),", lambda m: "B64_POOL(%s,%s%d," % (m[1], m[2], int(m[3]) + d.get(m[1], 0)), open(sys.argv[1]).read()))' $< >$@.tmp
COMMON += -DB64_RDPQ_DEBUG=1 -DB64_POOLS_DEF='"pools-rdpq.def"'
B64_POOLS := $(GEN)/pools-rdpq.def
B64_GENERATED_HEADERS += $(B64_POOLS)
$(B64_POOLS): $(B64_POOLS_SRC) plat/n64/module.mk
	@mkdir -p $(dir $@)
	$(RDPQ_POOLS)
	@mv $@.tmp $@
ifneq ($(B64_POOLS_STOCK_SRC),)
COMMON += -DB64_POOLS_STOCK_DEF='"pools-rdpq-stock.def"'
B64_GENERATED_HEADERS += $(GEN)/pools-rdpq-stock.def
$(GEN)/pools-rdpq-stock.def: $(B64_POOLS_STOCK_SRC) plat/n64/module.mk
	@mkdir -p $(dir $@)
	$(RDPQ_POOLS)
	@mv $@.tmp $@
endif
endif
# Diagnostic builds only: a scene's pictures on a console with a SummerCart64
# go over its USB to tools/net/hwshot.py (plat/n64/sys.c), each drawn in the
# next of four variants (engine/render/geom.c b64_hw_variant).
COMMON += $(if $(filter 1,$(B64_HWSHOT)),-DB64_HWSHOT=1)
# Diagnostic builds only: online play's frames into a ring in the SC64's
# SDRAM above the cart, frozen by START (plat/n64/sys.c, tools/net/fbring.py).
COMMON += $(if $(filter 1,$(B64_FBRING)),-DB64_FBRING=1)
# Test and measurement builds only (architecture D27): with an Expansion
# Pak the screen starts in mode B64_PAK_MODE (0 320x240, 1 640x240, 2
# 640x400 interlaced; plat/n64/surfaces.c) instead of 320x240, for scenes
# with no front end (scripted timing routes, the fatal screen's probes).
# The RESOLUTION option, when a front end applies it, still decides.
ifneq ($(filter-out 0 1 2,$(B64_PAK_MODE)),)
$(error B64_PAK_MODE must be 0, 1 or 2, not '$(B64_PAK_MODE)')
endif
COMMON += $(if $(B64_PAK_MODE),-DB64_PAK_MODE=$(B64_PAK_MODE))
# Opt-in PC-sampling probe (plat/n64/pc-profile.c; measurement builds only):
#   B64_PCPROF=game|frame B64_PCPROF_FIRST=N B64_PCPROF_LAST=M
#   [B64_PCPROF_PERIOD_US=500] [B64_PCPROF_SAMPLES=4096]
# on the make line or in the environment. The settings are stamped in
# $(BUILD_DIR)/pcprof.cfg, so a change (or dropping the probe) recompiles
# and relinks.
PCPROF_CFG := $(strip $(B64_PCPROF) $(B64_PCPROF_FIRST) $(B64_PCPROF_LAST) $(B64_PCPROF_PERIOD_US) $(B64_PCPROF_SAMPLES))
ifneq ($(strip $(B64_PCPROF)),)
ifeq ($(filter $(B64_PCPROF),game frame),)
$(error B64_PCPROF must be game or frame, not '$(B64_PCPROF)')
endif
ifeq ($(and $(B64_PCPROF_FIRST),$(B64_PCPROF_LAST)),)
$(error B64_PCPROF needs B64_PCPROF_FIRST and B64_PCPROF_LAST (game ticks))
endif
B64_CART_SOURCES += plat/n64/pc-profile.c
$(BUILD_DIR)/cart/plat/n64/pc-profile.o: $(BUILD_DIR)/pcprof.cfg
$(BUILD_DIR)/cart/plat/n64/pc-profile.o: N64_CFLAGS += -DB64_PCPROF_FRAME=$(if $(filter frame,$(B64_PCPROF)),1,0) \
 -DB64_PCPROF_FIRST=$(B64_PCPROF_FIRST) -DB64_PCPROF_LAST=$(B64_PCPROF_LAST) \
 $(if $(B64_PCPROF_PERIOD_US),-DB64_PCPROF_PERIOD_US=$(B64_PCPROF_PERIOD_US)) \
 $(if $(B64_PCPROF_SAMPLES),-DB64_PCPROF_SAMPLES=$(B64_PCPROF_SAMPLES))
endif
$(ELF): $(BUILD_DIR)/pcprof.cfg
$(BUILD_DIR)/pcprof.cfg: FORCE
	@mkdir -p $(dir $@)
	@if [ ! -f $@ ] || [ "$$(cat $@)" != "$(PCPROF_CFG)" ]; then echo "$(PCPROF_CFG)" >$@; fi
