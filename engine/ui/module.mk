# SPDX-License-Identifier: MIT
# engine/ui: the front end (include/b64/ui.h). ui.c is the resident driver,
# msg.c the resident message lines (eng_msg); front_*.c are code unit
# `front` (engine/code/units.def); split.c is code unit `split`'s match tick;
# init_front.c and init_msg.c are the front end's and the message lines'
# boot in code unit `init`.
# ext.c: version 2's resident helpers (n64-ui.md 6), empty without B64_UI_EXT.
B64_SOURCES += engine/ui/ui.c engine/ui/msg.c engine/ui/ext.c engine/ui/split.c engine/ui/init_front.c engine/ui/init_msg.c \
 $(sort $(wildcard engine/ui/front_*.c))
# Code unit `front` is built for size on the cart (docs/design/codefit.md):
# 4 pages, not 5; menus have no frame-time cost to lose.
$(BUILD_DIR)/cart/engine/ui/front_%.o: N64_CFLAGS += -Os
