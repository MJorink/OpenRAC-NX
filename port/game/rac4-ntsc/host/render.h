/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/* What Deadlocked's world is drawn with: the draw callback running (wide_view.c), whose quads and
 * strips are its owner's, and whether the world's quad is being drawn (world_quad.c). */
#pragma once

#include <stdint.h>

#include "openrac/guest.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The running draw callback's argument and function, 0 outside them, and how many world quads it
 * has drawn so far. */
extern gaddr rac4_draw_owner;
extern gaddr rac4_draw_callback;
extern unsigned rac4_draw_ordinal;

/* How many times func_0044DB58 is running: its strip is the quad itself, already recorded. */
extern int rac4_in_world_quad;

/* How many times func_0044DAB0 or func_L01_0054FF10 is running: its strip is a quad of the world. */
extern int rac4_in_corner_quad;

/* Set while a frame made for a 4:3 picture is drawn (a weapon's upgrade, host/screen.c): the flat
 * quad behind it all reaches the sides of a wider one. */
extern int rac4_quads_wide;

/* Records four corners (four floats each) with the texture now set as a quad of the world: a scene's
 * monitor (a panel the game drew, or a picture, and the lines over it), an arena's screens. The window
 * draws the quads after the strips and the world, in their order; as strips, the black surface behind
 * the screens hid them. Returns 0 when the texture is neither a panel nor a picture of the game's. */
int rac4_corner_quad(gaddr positions, gaddr colours, gaddr coordinates);

/* How visible the moby of `record` (its bytes in the game's memory or a copy) is while it is a vehicle
 * that comes in: 0 to 0x80, and 0x80 for any other. */
int rac4_arrival_fade(const uint8_t* record);

#ifdef __cplusplus
}
#endif
