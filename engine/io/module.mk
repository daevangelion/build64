# SPDX-License-Identifier: MIT
# engine/io: the cart's reads. The scene's whole route (tools/routec --header
# writes it beside route_blob.h) sits in the ROM at B64_ROUTE_ROM_OFFSET
# (include/b64/route.h, 0x1F0000), below the pack (engine/res/module.mk; this
# fragment sorts first, n64tool takes increasing offsets): a route over
# B64_ROUTE_EMBED bytes is read from there through engine/io.
# n64tool counts offsets from the end of the 4 KiB ROM header.
B64_ROM_FILES += --offset 2027520 $(GEN)/route_blob.h.bin
B64_ROM_DEPS += $(GEN)/route_blob.h
