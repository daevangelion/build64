# SPDX-License-Identifier: MIT
# B64_SHARP=1 (measurement builds): play and trace scenes draw with the
# TEXTURES option SHARP (engine/test/trace.c), the front end's absent.
COMMON += $(if $(filter 1,$(B64_SHARP)),-DB64_SHARP=1)
# engine/test: map scenes (the loader hook and the posed-camera frame) and
# game trace scenes (route version 3, engine/test/trace.c); split.c is code
# unit `split`'s match start; init_route.c and init_play.c the route's and
# the game's checks at boot (code unit `init`).
B64_SOURCES += engine/test/scene3d.c engine/test/trace.c engine/test/split.c engine/test/statlog.c engine/test/init_route.c \
 engine/test/init_play.c
# B64_GAME names the game the build links: empty for none, `test` for the
# engine's synthetic test game (B64_TEST=1 builds only), or a game tree whose
# game/NAME/module.mk adds its sources under ifeq ($(B64_GAME),NAME). A
# trace scene names its game; the engine refuses to run it with another.
B64_GAME ?=
ifneq ($(word 2,$(B64_GAME)),)
$(error B64_GAME names one game)
endif
ifeq ($(B64_GAME),test)
ifneq ($(B64_TEST),1)
$(error B64_GAME=test needs B64_TEST=1)
endif
B64_SOURCES += engine/test/testgame.c engine/test/tgame_a.c engine/test/tgame_b.c engine/test/tgame_c.c
B64_CODE_UNIT_FRAGMENTS += engine/test/units.def
endif
B64_GENERATED_HEADERS += $(GEN)/game_select.h
# FORCE: a change of B64_GAME rewrites the header; the same value leaves it alone.
GAME_SELECT = '\#define B64_GAME_NAME "$(B64_GAME)"\n\#define B64_GAME_IS_TEST $(if $(filter test,$(B64_GAME)),1,0)\n'
$(GEN)/game_select.h: FORCE
	@mkdir -p $(dir $@)
	@printf $(GAME_SELECT) | cmp -s - $@ || printf $(GAME_SELECT) >$@
