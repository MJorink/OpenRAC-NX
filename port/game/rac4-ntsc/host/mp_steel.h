/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The pen that draws Deadlocked's menu design (mpui/steel.h) into the game's picture, and the
 * disc's shapes it needs. Works in every program: the shapes are in the interface's layouts, which
 * stay in memory. */
#ifndef OPENRAC_RAC4_MP_STEEL_H
#define OPENRAC_RAC4_MP_STEEL_H

#include "mpui/steel.h"
#include "openrac/mp_front.h"

/* Draws on the game's 512 by 416 screen, in its pixels, where the caller is in the frame. */
extern const openrac_steel_pen rac4_steel_pen;

/* The same from `origin` on, the top left of a split-screen view, its pixels `size` large. The
 * caller keeps `origin` while the pen draws. */
openrac_steel_pen rac4_steel_pen_at(const float origin[2], float size);

/* Shape `number` of a frame's corners, its lines as quads one pixel wide, from its middle in shares
 * of that screen. Returns 0 while the layouts are not in memory. */
int rac4_steel_shape(int number, openrac_front_shape* out);

#endif
