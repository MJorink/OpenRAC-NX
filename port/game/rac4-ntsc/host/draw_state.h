/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/* What Deadlocked's 2D layer is drawn with (draw_state.c): the blend, the wrap, the cut and the
 * stencil the game has set by now, and the screen it draws on. */
#pragma once

#include <stdint.h>

#include "openrac/guest.h"
#include "openrac/ui.h"

/* The loaded program's word for the front end's global at `a`: every program carries the front
 * end's code with globals of its own (host/program.c). */
#define RAC4_WORD(T, a) GREF(T, OPENRAC_DATA(a))

/* The OPENRAC_BLEND_* the game's blend is. */
int rac4_blend(void);

/* The OPENRAC_UI_* flags a quad drawn now has: added or mixed, a shape of the stencil or outside
 * it, and, for a quad of an image, repeated past its edges. */
uint32_t rac4_quad_flags(int textured);

/* Puts the console's drawing coordinates (`x`, `y`, sixteenths) on the game's screen, in its
 * pixels from the top left. */
void rac4_from_chip(int x, int y, float* out_x, float* out_y);

/* The offset the game adds to what it draws now, in sixteenths: its view's. */
int rac4_offset_x(void);
int rac4_offset_y(void);

/* The size of the game's screen in pixels: 512 x 416, or its progressive modes'. */
void rac4_screen_size(int* width, int* height);

/* How far the picture reaches past the game's screen on each side, in its pixels, whatever the
 * player's HUD setting (hud.c). */
int rac4_picture_beside(void);

/* How many rows the console's letterbox bars cover, at the top and at the bottom each, that this picture
 * shows (letterbox.c). */
float rac4_letterbox_open(void);

/* An element drawn out over a wider picture (hud.c, title_part): what the 2D routines draw left of
 * `split` moves by `left`, the rest by `right`, corner by corner, and text whole by `text`, and all of it
 * by `down`; all in the game's pixels. NULL ends it. */
typedef struct {
    float split, left, right, text, down;
} rac4_spread;

void rac4_spread_set(const rac4_spread* spread);

/* Hands the shared 2D layer the game's screen. Later calls do nothing. */
void rac4_ui_install(void);

/* The cut opened to the whole screen. */
void rac4_whole_screen(void);

/* What a routine that draws over all there is leaves set: nothing tested. */
void rac4_draw_everywhere(void);

/* What the console's copy of the drawn frame to the shown one leaves set for the drawing after it. */
void rac4_after_copy(void);

/* Cuts what follows to `rect` (first column and line, then the ones past the last) within the cut
 * the game has set; NULL: the game's cut alone again. */
void rac4_cut_to(const float rect[4]);
