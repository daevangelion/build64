# SPDX-License-Identifier: MIT
# engine/ui: the front end (include/b64/ui.h). ui.c is the resident driver,
# msg.c the resident message lines (eng_msg); front_*.c are code unit
# `front` (engine/code/units.def); split.c is code unit `split`'s match tick.
B64_SOURCES += engine/ui/ui.c engine/ui/msg.c engine/ui/split.c $(sort $(wildcard engine/ui/front_*.c))
