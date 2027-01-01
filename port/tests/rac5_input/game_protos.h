/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A stand-in for hostgen's game_protos.h, for the unit test of Size Matters' cameras, menus and
 * options (rac5_input_test.c) without a disc: only what those pieces call or replace. */
#ifndef OPENRAC_GAME_PROTOS_H
#define OPENRAC_GAME_PROTOS_H

#include "openrac/guest.h"

/* camera_look.c: the follow camera's three steps and the hero's own view. */
void func_L01_00D4FEA8(void);
void func_L01_00D514E0(void);
void func_L01_00D51268(void);
void func_L01_00DB4538(gaddr hero);

/* camera_distance.c: the follow camera's reset, and the step of its distance. */
void func_L01_00D4DA68(void);
void func_L01_00D4F968(void);

/* menu_mouse.c: a list's step, the box of an element, a sound. */
int func_L01_00E04A28(gaddr list, int pressed);
int func_L01_00DF9A88(unsigned int element, gaddr box, float time);
int func_L01_00E013A0(int sound);

/* menu_grids.c: the text of another weapon or gadget, and a glow that begins again. */
void func_L01_00E1E520(void);
void func_L01_00E0CAA0(void);
void func_L01_00DFDF60(gaddr glow);

/* options.c: the game makes its settings. */
void func_L01_00D72448(gaddr settings, int anew);

#endif
