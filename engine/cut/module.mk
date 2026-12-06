# SPDX-License-Identifier: MIT
# engine/cut: the cutscene player (B64V, include/b64/snd.h eng_cut_*). A
# build whose game never calls it keeps none of it (--gc-sections).
B64_SOURCES += engine/cut/cut.c
