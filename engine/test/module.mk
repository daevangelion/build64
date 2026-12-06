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
# B64_TEST_RATE=40: the test game declares 40 game ticks a second (testgame.c).
COMMON += $(if $(B64_TEST_RATE),-DB64_TEST_RATE=$(B64_TEST_RATE)u)
# B64_TEST_XHAIR=1: the test game declares CROSSHAIR on and draws its
# half-blend check (testgame.c game_draw_2d).
COMMON += $(if $(B64_TEST_XHAIR),-DB64_TEST_XHAIR=1)
endif
# B64_GAME=duke before game/duke exists (no game/duke/module.mk): the
# engine's stand-in, Duke Nukem 3D's declaration only (engine/test/dukestub.c),
# so the engine links and boots with Duke's rate, pad table and packet. It
# drops out by itself once the game tree lands.
ifeq ($(B64_GAME)$(wildcard game/duke/module.mk),duke)
B64_SOURCES += engine/test/dukestub.c
endif
# The build's pool table (include/b64/mem.h B64_POOLS_DEF; the size gate
# reads B64_POOLS, test/run/scene.py picks it by B64_GAME): Shadow Warrior's
# own rows (docs/specs/sw-sim.md 6.2), the Expansion Pak's, with the stock
# 4 MiB table the boot takes without a Pak (B64_POOLS_STOCK_DEF); Duke
# Nukem 3D's stock 4 MiB table (docs/specs/duke-sim.md 5, duke-cook.md 10);
# every other game Blood's include/b64/pools.def. A build directory keeps
# one game's objects.
ifeq ($(B64_GAME),sw)
COMMON += -DB64_POOLS_DEF='"b64/pools-sw.def"' -DB64_POOLS_STOCK_DEF='"b64/pools-sw-stock.def"'
B64_POOLS_SRC := include/b64/pools-sw.def
B64_POOLS_STOCK_SRC := include/b64/pools-sw-stock.def
B64_POOLS := $(B64_POOLS_SRC)
else ifeq ($(B64_GAME),duke)
# (B64_POOLS_GAME: a game's own stock table, for engine/test/unit.c's checks)
COMMON += -DB64_POOLS_DEF='"b64/pools-duke.def"' -DB64_POOLS_GAME=1
B64_POOLS_SRC := include/b64/pools-duke.def
B64_POOLS := $(B64_POOLS_SRC)
else
B64_POOLS_SRC := include/b64/pools.def
endif
# B64_SW: 1 when the build can run a 3D Realms game (B64_GAME=sw or duke,
# the synthetic test game, or no game: engine scenes and host harnesses); 0
# in another game's build (Blood), which compiles out the engine paths only
# those games use (their view of the frame, pad tables, 40 Hz schedule,
# picanm save records, gotpic, blend levels, large skies, packet runs).
# B64_TILE_VIEWS: the render-to-tile path (TV cameras, sw-view.md 5.4),
# kept in the source but off in every build (no game uses it).
B64_SW := $(if $(filter-out sw duke test,$(B64_GAME)),0,1)
B64_TILE_VIEWS ?= 0
COMMON += -DB64_SW=$(B64_SW) -DB64_TILE_VIEWS=$(B64_TILE_VIEWS)
B64_GENERATED_HEADERS += $(GEN)/game_select.h
# FORCE: a change of B64_GAME rewrites the header; the same value leaves it alone.
GAME_SELECT = '\#define B64_GAME_NAME "$(B64_GAME)"\n\#define B64_GAME_IS_TEST $(if $(filter test,$(B64_GAME)),1,0)\n'
$(GEN)/game_select.h: FORCE
	@mkdir -p $(dir $@)
	@printf $(GAME_SELECT) | cmp -s - $@ || printf $(GAME_SELECT) >$@
