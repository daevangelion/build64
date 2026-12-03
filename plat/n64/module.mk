# SPDX-License-Identifier: MIT
# plat/n64: the cart back end of include/b64/gpu.h (rdpq triangles; docs/design/render.md 6).
B64_CART_SOURCES += plat/n64/gpu.c plat/n64/rsp_gpu.S
# plat/n64/fmt-sdk.c: no FILE streams but stdout and stderr on the cart, so
# newlib's stream machinery (setvbuf, fflush, the stream table) and abort's
# signal path stay out of the image.
B64_CART_LIBS += --wrap setvbuf --wrap abort
# RSP microcode (the SDK's rule for rsp*.S, which the Makefile's own .S rule
# would shadow): text and data images as rsp_gpu_{text,data,meta}_{start,end}.
RSP_GPU := $(BUILD_DIR)/cart/plat/n64/rsp_gpu
$(RSP_GPU).o: plat/n64/rsp_gpu.S | $(B64_SDK_DEPS)
	@mkdir -p $(dir $@)
	$(N64_CC) $(N64_RSPASFLAGS) -MMD -MP -MF $(RSP_GPU).d -MT $@ -L$(N64_LIBDIR) -nostartfiles -Wl,-Trsp.ld -Wl,--gc-sections \
	 -Wl,-Map=$(RSP_GPU).map -o $(RSP_GPU).elf $<
	$(N64_OBJCOPY) -O binary -j .text $(RSP_GPU).elf $(RSP_GPU).text.bin
	$(N64_OBJCOPY) -O binary -j .data $(RSP_GPU).elf $(RSP_GPU).data.bin
	$(N64_OBJCOPY) -O binary -j .meta --set-section-flags .meta=alloc,load $(RSP_GPU).elf $(RSP_GPU).meta.bin
	[ -s $(RSP_GPU).meta.bin ] || printf '\0' > $(RSP_GPU).meta.bin
	cd $(dir $@) && for s in text data meta; do \
	 $(N64_OBJCOPY) -I binary -O elf32-bigmips -B mips4300 --set-section-alignment .data=16 \
	  --redefine-sym _binary_rsp_gpu_$${s}_bin_start=rsp_gpu_$${s}_start --redefine-sym _binary_rsp_gpu_$${s}_bin_end=rsp_gpu_$${s}_end \
	  --redefine-sym _binary_rsp_gpu_$${s}_bin_size=rsp_gpu_$${s}_size rsp_gpu.$$s.bin rsp_gpu.$$s.o || exit 1; done
	$(N64_SIZE) -G $(RSP_GPU).elf
	$(N64_LD) -relocatable $(RSP_GPU).text.o $(RSP_GPU).data.o $(RSP_GPU).meta.o -o $@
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
