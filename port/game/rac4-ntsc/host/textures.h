/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/* Deadlocked's images by the handles its drawing routines are given (textures.c). */
#pragma once

#include <stdint.h>

#include "openrac/guest.h"
#include "openrac/ui_item.h"

/* The image the handle `texture` names, where the game keeps it. 0 when it names none that is known:
 * the frame's own buffers, or an image whose getter is not followed. */
int rac4_texture_image(uint64_t texture, openrac_game_ui_image* out);

/* The game keeps the picture or the palette at `data` in the place `block` that a handle names it
 * by, until another takes the place. */
void rac4_texture_place(int block, gaddr data);
/* As rac4_texture_place, for a picture whose texels are in the game's own order. */
void rac4_texture_place_tiled(int block, gaddr data);
/* The game draws into the place `block`: no picture noted there is in it any more. */
void rac4_texture_drawn_into(int block);
/* Whether handle `texture` names a panel the game drew into, whose picture only the window has. */
int rac4_texture_panel(uint64_t texture);
/* As rac4_texture_place, for a picture of `rows` rows, fewer than its handle's power of two. */
void rac4_texture_place_rows(int block, gaddr data, int rows);

/* Whether the handle `texture` names the frame itself, not an image: the buffer drawn in or the one
 * shown (a texel a pixel), or the game's small copies of the first (0x004FB4E0). The size of the
 * whole frame in its texels goes to `width` and `height`. */
int rac4_texture_frame(uint64_t texture, float* width, float* height);

/* Whether handle `texture` names the round mask of the effects' heat haze (effect texture 0x3B). */
int rac4_texture_haze_mask(uint64_t texture);

/* What a handle names, for the world's quads (common/lib/strip_state.h's openrac_strip_image). */
int rac4_strip_image(uint64_t texture, openrac_game_ui_image* out);

/* The port's picture that holds the sides beside a full-screen picture ("R4", 0x11). */
#define RAC4_PICTURE_SIDES 0x52340011u
