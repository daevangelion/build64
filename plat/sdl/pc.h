/* SPDX-License-Identifier: MIT */
#ifndef B64_PC_H
#define B64_PC_H
#include <stdint.h>
#include <SDL.h>
/* The PC platform's parts (plat/sdl): main.c owns the window and the loop,
 * gl.c the picture, input.c the pads, snd.c the audio device. */
typedef struct {
 int res_w, res_h;      /* the picture (0: the window's 4:3 area) */
 int present_linear;    /* the picture to the window: 1 linear, 0 nearest */
 int finish;            /* wait for the GPU at every frame's end (timing runs) */
 int mouse_invert;
 int32_t mouse_turn_q16, mouse_look_q16; /* angle units (16.16) per mouse count */
} pc_options_t;
extern pc_options_t pc_options;
extern SDL_Window *pc_window;
/* gl.c. After the GL context exists: the functions, programs, buffers. */
int pc_gl_boot(int es);
/* The picture's size in pixels (a multiple of nothing; 4:3 is drawn
 * undistorted). Any time outside a frame. */
void pc_gl_size(int w, int h);
void pc_gl_picture_size(int *w, int *h);
/* The picture to the window (letterboxed) and the buffer swap. */
void pc_present(void);
/* input.c */
void pc_input_boot(void);
void pc_input_event(const SDL_Event *e);
/* Mouse capture (relative mode) on or off. */
void pc_input_capture(int on);
/* snd.c: no audio device (timing and picture runs). */
void pc_snd_disable(void);
/* input.c, test tooling: online play's game input from port `slot`'s pad
 * events of a compiled route (`data` kept by the caller). */
void pc_input_route(const uint8_t *data, uint32_t bytes, unsigned slot);
#endif
