# SPDX-License-Identifier: MIT
# plat/sdl: the PC build (`make pc`, docs/BUILDING.md 7). SDL2 window, input
# and audio, an OpenGL 3.3 core / OpenGL ES 3.0 back end of include/b64/gpu.h.
# It replaces the host's software back end, its WAV audio and its padless
# input; the rest of the host model (plat/host/sys.c, save.c) is shared.
B64_PC_SOURCES += plat/sdl/main.c plat/sdl/gl.c plat/sdl/input.c plat/sdl/snd.c
B64_PC_REPLACES += plat/host/gpu.c plat/host/snd.c
PC_SDL_CFLAGS ?= $(shell pkg-config --cflags sdl2 2>/dev/null || echo -I/usr/include/SDL2)
PC_SDL_LIBS ?= -lSDL2
.PHONY: pc
# The PC's default route is the shipping cart's front end.
pc: SCENE = test/scenes/cart-blood.route
