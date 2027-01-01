/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/* The window's sides beside a full-screen picture of a game's (a menu's background, a loading
 * screen) when the picture setting is wider than 4:3: the picture shrunk, blurred and darkened over
 * the whole window, drawn before the picture itself, as Going Commando's title has it
 * (rac2/host/picture.c). Up Your Arsenal's and Deadlocked's. */
#pragma once

#include <stdint.h>

/* Draws the sides for the picture of `height` rows (512 at most) of `width` pixels (a multiple of 8,
 * 512 at most), 32-bit RGBA at `rgba`, kept as port picture `id` until the pixels change. Does nothing
 * in a 4:3 window or for a picture of another size. */
void openrac_picture_sides(uint32_t id, const uint8_t* rgba, int width, int height);

/* The same, but the sides go on from the picture with no line between them: it is mirrored at its
 * edges, and grows softer and darker outwards. */
void openrac_picture_sides_joined(uint32_t id, const uint8_t* rgba, int width, int height);
